//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/pass.hh"

#include <stdexcept>
#include <unordered_set>

namespace tapis {

  namespace tf = termface::core;

  //*-- QuerySlice
  Problem QuerySlice::transform(const Problem &problem) {
    auto &context = problem.context();
    const auto &assertions = problem.assertions();
    std::unordered_map<tf::Expr, std::vector<std::size_t>> definitions;
    std::vector<std::size_t> pending;
    for(std::size_t i = 0; i < assertions.size(); ++i) {
      const auto &clause = assertions[i].chc();
      if(!clause) throw std::invalid_argument("Query slicing requires Horn clauses");
      if(clause->guard->sy_equals(context.Bool.False())) continue;
      if(clause->is_query()) {
        pending.push_back(i);
      } else {
        definitions[problem.predicate_of(clause->head).symbol()].push_back(i);
      }
    }

    // Follow every definition of a reachable predicate once, including cycles.
    // In a closed assertion the only free symbols are predicate declarations.
    std::unordered_set<tf::Expr> reachable;
    std::vector<bool> keep(assertions.size());
    while(!pending.empty()) {
      auto index = pending.back();
      pending.pop_back();
      keep[index] = true;
      for(const auto &symbol: context.free_variables(assertions[index].formula())) {
        if(!reachable.insert(symbol).second) continue;
        auto it = definitions.find(symbol);
        if(it != definitions.end()) pending.insert(pending.end(), it->second.begin(), it->second.end());
      }
    }

    _removed.clear();
    std::vector<Predicate> predicates;
    for(const auto &predicate: problem.predicates()) {
      if(reachable.contains(predicate.symbol())) {
        predicates.push_back(predicate);
      } else {
        _removed.push_back(predicate.symbol());
      }
    }

    // Keep source order and atom identity, including signedness overrides at calls.
    Problem::ArgumentSignedness signedness;
    auto record = [&](const tf::Expr &atom) {
      const auto &predicate = problem.predicate_of(atom);
      std::vector<bool> flags;
      bool differs = false;
      for(std::size_t i = 0; i < predicate.parameters().size(); ++i) {
        bool flag = problem.is_unsigned_argument(atom, i);
        flags.push_back(flag);
        differs |= flag != predicate.parameter_info(i).is_unsigned;
      }
      if(differs) signedness.emplace(atom, std::move(flags));
    };
    std::vector<Assertion> selected;
    for(std::size_t i = 0; i < assertions.size(); ++i) {
      if(!keep[i]) continue;
      const auto &clause = *assertions[i].chc();
      for(const auto &atom: clause.body) record(atom);
      if(!clause.is_query()) record(clause.head);
      selected.push_back(assertions[i]);
    }
    return Problem(context, std::move(predicates), std::move(selected), std::move(signedness));
  }

  Solution QuerySlice::lift(Solution solution) const {
    // Removed heads may be interpreted as true. No live clause depends on them.
    for(const auto &symbol: _removed) {
      solution.emplace(symbol, symbol->context().Bool.True());
    }
    return solution;
  }

}
