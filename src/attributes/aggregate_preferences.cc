//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/attributes/attribute_synthesizer.hh"

#include <algorithm>
#include <set>
#include "tapis/aggregation/term.hh"
#include "tapis/quantifier.hh"

namespace tapis::attributes {

  namespace {

    // Learn the value written into a prefix table on its initialized range.
    // The cursor is a candidate upper bound, not an array size assumption.
    void prefer_tables(const Predicate *predicate, const LearningView &view, const QuantifierManager &manager,
                       AttributeManager &attributes, Preferences &preferences) {
      auto &context = predicate->symbol()->context();
      const auto &indices = manager.quantifiers(view.source ? view.source : predicate);
      const auto &parameters = predicate->parameters();
      auto zero = context.Int.value("0")->expr();
      for(const auto &column: view.dimensions) {
        auto term = aggregation::Term::match(column);
        if(!term || !term->native() || !term->lower()->sy_equals(zero)) { continue; }
        const auto &end = term->upper();
        for(const auto &index: indices) {
          if(index->quantifier != end || index->array == term->array() || !index->accessor->sort()->is_int()) {
            continue;
          }
          auto &group = preferences.emplace_back();
          for(std::size_t i = parameters.size(); i-- > 0;) {
            auto cursor = parameters[i];
            if(!cursor->sort()->is_int() || !is_index_candidate(predicate->parameter_buckets()[i])) { continue; }
            if(auto bound = project_term(view, cursor)) {
              auto inside = context.And(context.le(zero, end), context.lt(end, *bound));
              auto equal = context.eq(index->accessor, column);
              group.push_back(attributes.get_attribute(predicate, context.implies(inside, equal)));
            }
          }
        }
      }
    }

    // A stored constant suggests a linear prefix sum. On a scan, try
    // accumulator equalities with the most local cursor first.
    void prefer_sums(const Predicate *predicate, const LearningView &view, const ProgramTermAnalysis &program,
                     AttributeManager &manager, Preferences &preferences) {
      auto &context = predicate->symbol()->context();
      auto zero = context.Int.value("0")->expr();
      std::vector<tf::Expr> sums;
      std::set<tf::Expr> bounds;
      const auto &parameters = predicate->parameters();
      for(const auto &column: view.dimensions) {
        auto term = aggregation::Term::match(column);
        if(!term || !term->native() || term->counted_value() || !term->lower()->sy_equals(zero)) { continue; }
        const auto &end = term->upper();
        if(std::ranges::find(parameters, end) == parameters.end() || view.aliases.contains(end)) { continue; }
        bounds.insert(end);
        sums.push_back(column);
      }
      if(sums.empty()) { return; }
      for(const auto &scalar: parameters) {
        if(!scalar->sort()->is_int() || bounds.contains(scalar) || view.aliases.contains(scalar)) { continue; }
        auto &group = preferences.emplace_back();
        for(auto it = sums.rbegin(); it != sums.rend(); ++it) {
          const auto &column = *it;
          group.push_back(manager.get_attribute(predicate, context.eq(scalar, column)));
        }
      }
      for(const auto &value: program.stored_integers()) {
        auto &group = preferences.emplace_back();
        for(const auto &column: sums) {
          auto end = aggregation::Term::match(column)->upper();
          group.push_back(manager.get_attribute(predicate, context.eq(column, context.mul(value, end))));
        }
      }
    }

    // Both matches and nonmatches can be accumulated in a scan. Prefer a
    // compatible prefix equality for scalars that do not supply a bound or
    // target. The tree still has to satisfy the entire implication sample.
    void prefer_counters(const Predicate *predicate, const LearningView &view, AttributeManager &manager,
                         Preferences &preferences) {
      if(!view.endpoints.empty() || std::ranges::find(view.buckets, index_quantifier_bucket) != view.buckets.end()) {
        return;
      }
      auto &context = predicate->symbol()->context();
      auto zero = context.Int.value("0")->expr();
      std::vector<tf::Expr> prefixes;
      std::set<tf::Expr> operands;
      for(const auto &column: view.dimensions) {
        auto term = aggregation::Term::match(column);
        if(!term || !term->native() || !term->counted_value()) { continue; }
        operands.insert(term->lower());
        operands.insert(term->upper());
        operands.insert(term->counted_value());
        if(term->lower()->sy_equals(zero)) { prefixes.push_back(column); }
      }
      if(prefixes.empty()) { return; }
      for(const auto &scalar: view.dimensions) {
        if(!scalar->is_constant() || !scalar->sort()->is_int() || operands.contains(scalar)) { continue; }
        auto &group = preferences.emplace_back();
        for(const auto &column: prefixes) {
          auto term = *aggregation::Term::match(column);
          group.push_back(manager.get_attribute(predicate, context.eq(scalar, column)));
          if(term.upper()->is_constant() && !view.aliases.contains(term.upper())) {
            group.push_back(manager.get_attribute(predicate, context.eq(scalar, context.sub(term.upper(), column))));
          }
        }
      }
    }

  } // namespace

  //*-- AttributeSynthesizer
  void AttributeSynthesizer::prefer_aggregates(const Predicate *predicate, const LearningView &view) {
    prefer_tables(predicate, view, _quantifiers, _manager, _preferences);
    if(view.source || !_program.stored_integers().empty()) {
      prefer_sums(predicate, view, _program, _manager, _preferences);
    }
    prefer_counters(predicate, view, _manager, _preferences);
  }

} // namespace tapis::attributes
