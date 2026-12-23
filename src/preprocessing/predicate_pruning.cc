//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/preprocessing/predicate_pruning.hh"

#include <stdexcept>

namespace tapis::preprocessing {

  namespace tf = termface::core;

  //*-- PredicatePruning
  Problem PredicatePruning::transform(const Problem &problem) {
    _removed.clear();
    auto &context = problem.context();
    const auto &predicates = problem.predicates();
    const auto &assertions = problem.assertions();
    const auto query = predicates.size();
    auto index = [&](const tf::Expr &atom) -> std::size_t { return &problem.predicate_of(atom) - predicates.data(); };

    std::vector<std::vector<std::size_t>> uses(query + 1), definitions(query + 1);
    std::vector<std::size_t> heads(assertions.size()), pending(assertions.size());
    std::vector<bool> reachable(query + 1), keep(assertions.size());
    std::vector<std::size_t> work;
    auto mark = [&](std::size_t vertex) {
      if(!reachable[vertex]) {
        reachable[vertex] = true;
        work.push_back(vertex);
      }
    };
    for(std::size_t i = 0; i < assertions.size(); ++i) {
      const auto &clause = assertions[i].chc();
      if(!clause) throw std::invalid_argument("Predicate pruning requires Horn clauses");
      if(clause->guard->sy_equals(context.Bool.False())) continue;
      heads[i] = clause->is_query() ? query : index(clause->head);
      definitions[heads[i]].push_back(i);
      pending[i] = clause->body.size();
      for(const auto &atom: clause->body) uses[index(atom)].push_back(i);
      if(clause->body.empty()) mark(heads[i]);
    }

    // Each premise occurrence must be discharged, including repeated atoms.
    while(!work.empty()) {
      auto predicate = work.back();
      work.pop_back();
      for(auto i: uses[predicate]) {
        if(--pending[i] == 0) mark(heads[i]);
      }
    }

    // Only enabled rules contribute to a query, even when some other
    // definition of the same head is reachable.
    std::vector<bool> relevant(query + 1);
    work.push_back(query);
    while(!work.empty()) {
      auto predicate = work.back();
      work.pop_back();
      for(auto i: definitions[predicate]) {
        if(pending[i]) continue;
        keep[i] = true;
        for(const auto &atom: assertions[i].chc()->body) {
          auto next = index(atom);
          if(!relevant[next]) {
            relevant[next] = true;
            work.push_back(next);
          }
        }
      }
    }

    std::vector<Predicate> retained;
    for(std::size_t i = 0; i < predicates.size(); ++i) {
      if(relevant[i]) {
        retained.push_back(predicates[i]);
      } else {
        _removed.emplace(predicates[i].symbol(), reachable[i] ? context.Bool.True() : context.Bool.False());
      }
    }
    Problem::ArgumentSignedness flags;
    auto record = [&](const tf::Expr &atom) {
      auto it = problem.argument_signedness().find(atom);
      if(it != problem.argument_signedness().end()) flags.insert(*it);
    };
    std::vector<Assertion> rules;
    for(std::size_t i = 0; i < assertions.size(); ++i) {
      if(!keep[i]) continue;
      const auto &clause = *assertions[i].chc();
      for(const auto &atom: clause.body) record(atom);
      if(!clause.is_query()) record(clause.head);
      rules.push_back(assertions[i]);
    }
    return Problem(context, std::move(retained), std::move(rules), std::move(flags));
  }

  Solution PredicatePruning::lift(Solution solution) const {
    solution.insert(_removed.begin(), _removed.end());
    return solution;
  }

} // namespace tapis::preprocessing
