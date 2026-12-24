//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/quantifier.hh"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include "tapis/options.hh"

namespace tapis {

  namespace tf = termface::core;

  static bool observes_array(const Predicate *predicate, std::size_t i) {
    if(predicate->parameter_info(i).is_shadow && get_options().ice.qdt.abstract_summary_input_arrays) { return false; }
    return predicate->parameters()[i]->sort()->is_sized_array();
  }

  //*-- QuantifierManager
  QuantifierManager::QuantifierManager(const Problem &problem, unsigned long quantifier_per_array) : _problem(problem) {
    add_indices(quantifier_per_array, true);
  }

  bool QuantifierManager::can_quantify(const Predicate *predicate) const {
    for(std::size_t i = 0; i < predicate->parameters().size(); ++i) {
      if(observes_array(predicate, i)) { return true; }
    }
    return false;
  }

  void QuantifierManager::increase(unsigned long count) { add_indices(count, false); }

  void QuantifierManager::add_indices(unsigned long count, bool inject) {
    for(const auto &declaration: _problem.predicates()) {
      auto predicate = &declaration;
      auto &indices = _quantifiers[predicate];
      auto &accesses = _injected_access_variables[predicate];
      const auto &parameters = predicate->parameters();
      for(std::size_t i = 0; i < parameters.size(); ++i) {
        const auto &array = parameters[i];
        const auto &info = predicate->parameter_info(i);
        if(!observes_array(predicate, i)) { continue; }
        auto sort = std::static_pointer_cast<tf::SizedArraySort>(array->sort());

        auto access = [&](const tf::Expr &index, const std::string &name) {
          auto accessor = context().constant("!" + info.name + name + "@0", sort->element());
          auto &entry = _storage.emplace_back(std::make_unique<QuantifierInfo>());
          *entry = {index, accessor, predicate, array, predicate->length(i)};
          return entry.get();
        };
        for(unsigned long j = 0; j < count; ++j) {
          auto name = "!k" + std::to_string(_qc++);
          indices.push_back(access(context().Int.constant(name + "@0"), name));
        }

        // Accesses at existing scalar indices are independent of refinement.
        if(inject) {
          for(std::size_t j = 0; j < parameters.size(); ++j) {
            if(parameters[j]->sort()->is_int() && is_index_candidate(predicate->parameter_buckets().at(j))) {
              accesses.push_back(access(parameters[j], "!" + predicate->parameter_info(j).name));
            }
          }
        }
      }
    }
  }

  tf::Expr QuantifierManager::quantify(const Predicate *predicate, tf::Expr body, tf::Quantifier kind,
                                       bool only_substitute) const {
    const auto &indices = quantifiers(predicate);
    std::unordered_map<tf::Expr, tf::Expr> substitutions;
    for(auto accesses: {&indices, &injected_accesses(predicate)}) {
      for(auto qi: *accesses) {
        auto fallback = qi->accessor->sort()->is_bool() ? context().Bool.False() : context().Int.value("0")->expr();
        substitutions.emplace(qi->accessor, context().SizedArray.select(qi->array, qi->quantifier, fallback));
      }
    }
    if(!substitutions.empty()) { body = context().substitute_free_constants(body, std::move(substitutions)); }
    if(only_substitute || indices.empty()) { return body; }
    const bool universal = kind == tf::Quantifier::forall;
    auto zero = context().Int.value("0")->expr();
    auto free = context().free_variables(body);
    if(std::none_of(indices.begin(), indices.end(),
                    [&](auto qi) { return std::find(free.begin(), free.end(), qi->quantifier) != free.end(); })) {
      // Even an index-independent classifier must respect empty domains.
      // An ordered tuple exists exactly when every participating array is nonempty.
      if(body->sy_equals(context().Bool.value(universal)->expr())) { return body; }
      std::vector<tf::Expr> nonempty;
      std::unordered_set<tf::Expr> arrays;
      for(auto qi: indices) {
        if(arrays.insert(qi->array).second) { nonempty.push_back(context().lt(zero, qi->length)); }
      }
      auto domain = context().And(std::move(nonempty));
      return universal ? context().implies(domain, body) : context().And(domain, body);
    }

    // Refinement interleaves indices from different arrays. Keep the ordering
    // guard local to each array, even when two arrays share a length.
    std::unordered_map<tf::Expr, tf::Expr> previous;
    std::vector<tf::Expr> variables, guards;
    for(auto qi: indices) {
      const auto &k = qi->quantifier;
      variables.push_back(k);
      auto &last = previous[qi->array];
      if(last) { guards.push_back(context().le(last, k)); }
      last = k;
      guards.push_back(context().le(zero, k));
      guards.push_back(context().lt(k, qi->length));
    }
    auto guard = context().And(std::move(guards));
    if(universal) { return context().forall(std::move(variables), context().implies(guard, body)); }
    return context().exists(std::move(variables), context().And(guard, body));
  }

} // namespace tapis
