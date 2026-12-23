//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/hornice/qdt/quantifier.hh"

#include <algorithm>
#include <stdexcept>
#include <unordered_map>
#include "tapis/engines/options.hh"

namespace tapis::HornICE::qdt {

  namespace tf = termface::core;

  //*-- QuantifierManager
  QuantifierManager::QuantifierManager(const Problem &problem, unsigned long quantifier_per_array)
      : _problem(problem) {
    add_indices(quantifier_per_array, true);
  }

  void QuantifierManager::increase(unsigned long count) {
    add_indices(count, false);
  }

  void QuantifierManager::add_indices(unsigned long count, bool inject) {
    for(const auto &declaration: _problem.predicates()) {
      auto predicate = &declaration;
      auto &indices = _quantifiers[predicate];
      auto &accesses = _injected_access_variables[predicate];
      const auto &parameters = predicate->parameters();
      for(std::size_t i = 0; i < parameters.size(); ++i) {
        const auto &array = parameters[i];
        const auto &info = predicate->parameter_info(i);
        if(info.is_shadow && get_options().ice.qdt.abstract_summary_input_arrays) {
          continue;
        }
        tf::Expr length;
        tf::Sort element;
        if(auto sized = std::dynamic_pointer_cast<tf::SizedArraySort>(array->sort())) {
          length = predicate->length(i);
          element = sized->element();
        } else if(auto sort = std::dynamic_pointer_cast<tf::ArraySort>(array->sort())) {
          if(!info.size_parameter) {
            throw std::invalid_argument("Missing length for " + info.name + " in " + predicate->name());
          }
          length = parameters.at(*info.size_parameter);
          element = sort->element();
        } else {
          continue;
        }

        auto access = [&](const tf::Expr &index, const std::string &name) {
          auto accessor = context().constant("!" + info.name + name + "@0", element);
          auto &entry = _storage.emplace_back(std::make_unique<QuantifierInfo>());
          *entry = {index, accessor, predicate, array, length};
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

  tf::Expr QuantifierManager::quantify(const Predicate *predicate, tf::Expr body, bool only_substitute) {
    const auto &indices = quantifiers(predicate);
    std::unordered_map<tf::Expr, tf::Expr> substitutions;
    for(auto accesses: {&indices, &injected_accesses(predicate)}) {
      for(auto qi: *accesses) {
        if(qi->array->sort()->is_sized_array()) {
          auto fallback = qi->accessor->sort()->is_bool() ? context().Bool.False() : context().Int.value("0")->expr();
          substitutions.emplace(qi->accessor, context().SizedArray.select(qi->array, qi->quantifier, fallback));
        } else {
          substitutions.emplace(qi->accessor, context().select(qi->array, qi->quantifier));
        }
      }
    }
    if(!substitutions.empty()) {
      body = context().substitute_free_constants(body, std::move(substitutions));
    }
    if(only_substitute || indices.empty()) {
      return body;
    }
    auto free = context().free_variables(body);
    if(std::none_of(indices.begin(), indices.end(), [&](auto qi) {
      return std::find(free.begin(), free.end(), qi->quantifier) != free.end();
    })) {
      return body;
    }

    // Refinement interleaves indices from different arrays. Keep the ordering
    // guard local to each array, even when two arrays share a length.
    std::unordered_map<tf::Expr, tf::Expr> previous;
    std::vector<tf::Expr> variables, guards;
    auto zero = context().Int.value("0")->expr();
    for(auto qi: indices) {
      const auto &k = qi->quantifier;
      variables.push_back(k);
      auto &last = previous[qi->array];
      if(last) {
        guards.push_back(context().le(last, k));
      }
      last = k;
      guards.push_back(context().le(zero, k));
      guards.push_back(context().lt(k, qi->length));
    }
    return context().forall(std::move(variables), context().implies(context().And(std::move(guards)), body));
  }

}
