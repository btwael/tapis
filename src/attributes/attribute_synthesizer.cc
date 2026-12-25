//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/attributes/attribute_synthesizer.hh"

#include <algorithm>
#include <utility>
#include "tapis/aggregation/term.hh"
#include "tapis/attributes/pattern_enumerator.hh"
#include "tapis/options.hh"
#include "tapis/quantifier.hh"

namespace tapis::attributes {

  namespace {

    void seed_endpoints(const Predicate *predicate, const LearningView &view, const QuantifierManager &quantifiers,
                        AttributeManager &manager, Preferences &preferences) {
      if(view.endpoints.empty()) { return; }
      auto &context = predicate->symbol()->context();
      auto one = context.Int.value("1")->expr();
      const auto &cells = quantifiers.quantifiers(view.source ? view.source : predicate);
      for(const auto &[array, endpoints]: view.endpoints) {
        std::vector<tf::Expr> indices;
        // An index reading a different array can describe its prefix table.
        // For observations of the same array prefer the loop cursor.
        for(auto it = view.endpoint_indices.rbegin(); it != view.endpoint_indices.rend(); ++it) {
          if(auto projected = project_term(view, *it)) { indices.push_back(*projected); }
        }
        if(indices.empty()) {
          if(array->sort()->is_array()) { continue; }
          // A predicate without a cursor can still describe a whole array.
          auto length = project_term(view, context.SizedArray.size(array));
          if(length) {
            for(const auto &q: endpoints) {
              preferences.push_back({manager.get_attribute(predicate, context.eq(q, *length))});
            }
          }
          continue;
        }
        std::stable_partition(indices.begin(), indices.end(), [&](const auto &index) {
          return std::none_of(cells.begin(), cells.end(),
                              [&](auto cell) { return cell->quantifier == index && cell->array == array; });
        });
        for(std::size_t j = 0; j < endpoints.size(); ++j) {
          auto &group = preferences.emplace_back();
          auto add = [&](const tf::Expr &value) {
            group.push_back(manager.get_attribute(predicate, context.eq(endpoints[j], value)));
          };
          for(std::size_t i = 0; i < indices.size(); ++i) { add(indices[(i + j) % indices.size()]); }
          for(const auto &index: indices) {
            add(context.add(index, one));
            add(context.sub(index, one));
          }
        }
      }
    }

    // In a conjunction, avoid closing the entire scalar branch with true
    // when a running total already agrees with all the implications.
    void prefer_accumulators(const Predicate *predicate, const LearningView &view, AttributeManager &manager,
                             Preferences &preferences) {
      if(!view.source || view.endpoints.empty() ||
         std::find(view.buckets.begin(), view.buckets.end(), index_quantifier_bucket) != view.buckets.end()) {
        return;
      }
      auto &context = predicate->symbol()->context();
      for(std::size_t i = 0; i < view.dimensions.size(); ++i) {
        auto scalar = view.dimensions[i];
        if(!scalar->is_constant() || view.buckets[i] != data_bucket || !scalar->sort()->is_int()) { continue; }
        auto &group = preferences.emplace_back();
        for(const auto &column: view.dimensions) {
          auto term = aggregation::Term::match(column);
          if(term && term->lower()->is_literal() && term->upper()->is_constant() && scalar != term->counted_value()) {
            group.push_back(manager.get_attribute(predicate, context.eq(scalar, column)));
          }
        }
      }
    }

    // Occurrence counters often have the index role, while a running sum
    // typically has the data role. Relate both directly to the observations.
    void seed_aggregates(const Predicate *predicate, const LearningView &view, const ProgramTermAnalysis &program,
                         AttributeManager &manager) {
      auto &context = predicate->symbol()->context();
      std::vector<tf::Expr> previous;
      for(const auto &column: view.dimensions) {
        auto term = aggregation::Term::match(column);
        if(!term) { continue; }
        bool prefix = term->lower()->is_literal();
        // A loop filling a prefix with c can maintain sum(a, 0, i) = c * i.
        if(!term->counted_value() && prefix && term->upper()->is_constant() && !view.aliases.contains(term->upper())) {
          for(const auto &value: program.stored_integers()) {
            manager.get_attribute(predicate, context.eq(column, context.mul(value, term->upper())));
          }
        }
        for(const auto &scalar: view.dimensions) {
          if(!scalar->is_constant() || !scalar->sort()->is_int() || scalar == term->counted_value()) { continue; }
          manager.get_attribute(predicate, context.eq(scalar, column));
          // A second pass may count nonmatches in the same prefix.
          if(term->counted_value() && prefix && term->upper()->is_constant() && !view.aliases.contains(term->upper())) {
            manager.get_attribute(predicate, context.eq(scalar, context.sub(term->upper(), column)));
          }
        }
        for(const auto &other: previous) {
          auto earlier = aggregation::Term::match(other);
          if(earlier->lower() != term->lower()) { continue; }
          if(earlier->upper() != term->upper() && (earlier->upper()->is_constant() || term->upper()->is_constant())) {
            continue;
          }
          if(earlier->kind() == term->kind() && earlier->counted_value() != term->counted_value()) { continue; }
          manager.get_attribute(predicate, context.eq(other, column));
        }
        previous.push_back(column);
      }
    }

  } // namespace

  //*-- AttributeSynthesizer
  AttributeSynthesizer::AttributeSynthesizer(QuantifierManager &quantifiers, const LearningViews &views)
      : _quantifiers(quantifiers), _program(quantifiers.problem()) {
    reset(views);
  }

  void AttributeSynthesizer::reset(const LearningViews &views) {
    _enumerators.clear();
    _preferences.clear();
    _manager.reset(views);
    auto &context = _quantifiers.context();
    for(const auto &[predicate, view]: views) {
      auto projected = _program.project(view.source ? view.source : predicate, view, _quantifiers);
      for(const auto &property: projected.properties) { _manager.get_attribute(predicate, property); }
      seed_endpoints(predicate, view, _quantifiers, _manager, _preferences);
      seed_aggregates(predicate, view, _program, _manager);
      if(_quantifiers.has_native_arrays() && !get_options().ice.qdt.aggregation.empty()) {
        prefer_aggregates(predicate, view);
      }
      if(_quantifiers.connective() == QuantificationPlan::Connective::conjunction) {
        prefer_accumulators(predicate, view, _manager, _preferences);
      }

      // Only domains with further batches need to survive seeding.
      auto &active = _enumerators[predicate];
      auto seed = [&](EnumerationTerms::Enumerators &domains) {
        for(auto &domain: domains) {
          if(domain->has_terminated()) { continue; }
          domain->enumerate();
          if(!domain->has_terminated()) { active.push_back(std::move(domain)); }
        }
      };

      // The tree breaks ties in insertion order. Program patterns come
      // after the index domains and before the data domains.
      EnumerationTerms terms(view, context, std::move(projected.indices));
      EnumerationTerms::Enumerators indices, data;
      terms.create_enumerators(predicate, _manager, context, indices, data);
      seed(indices);
      for(const auto &pattern: _program.patterns()) {
        if((!pattern.indices.empty() && terms.indices().empty()) || (!pattern.data.empty() && terms.data().empty())) {
          continue;
        }
        PatternEnumerator(pattern, predicate, terms, _manager, context).enumerate();
      }
      seed(data);
    }
  }

  bool AttributeSynthesizer::refine(const UnresolvedGroups &groups) {
    bool progress = false;
    for(const auto &[predicate, tied]: groups) {
      const auto &tests = attributes().at(predicate);
      auto start = tests.size();
      std::vector<tf::Expr> separators;
      for(const auto &enumerator: _enumerators.at(predicate)) {
        if(enumerator->has_terminated()) { continue; }
        for(const auto &group: tied) {
          if(auto test = enumerator->separator(group)) {
            separators.push_back(test);
            enumerator->enumerate();
            break;
          }
        }
      }

      // Prefer the next ordinary batch. If it leaves all signatures tied,
      // jump directly to a separating bound instead of counting up to it.
      auto useful = [&](const Attribute *test) {
        return std::any_of(tied.begin(), tied.end(), [&](const auto &group) { return test->separates(group); });
      };
      if(std::any_of(tests.begin() + start, tests.end(), useful)) {
        progress = true;
        continue;
      }
      for(const auto &test: separators) {
        auto previous = tests.size();
        auto attribute = _manager.get_attribute(predicate, test);
        if(tests.size() > previous && useful(attribute)) { progress = true; }
      }
    }
    return progress;
  }

} // namespace tapis::attributes
