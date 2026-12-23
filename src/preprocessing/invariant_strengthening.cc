//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/preprocessing/invariant_strengthening.hh"

#include <stdexcept>

namespace tapis::preprocessing {

  namespace tf = termface::core;

  //*-- InvariantStrengthening
  Problem InvariantStrengthening::transform(const Problem &problem) {
    _invariants.clear();
    const auto &analysis = problem.preanalysis();
    if(!analysis || !analysis->certified || analysis->strengthened) return problem;
    auto &context = problem.context();
    _invariants = analysis->invariants;

    // Constrain the premises of both rules and queries. Certification
    // establishes the corresponding head invariant for every enabled rule.
    std::vector<Assertion> assertions;
    for(const auto &assertion: problem.assertions()) {
      if(!assertion.chc()) throw std::invalid_argument("Invariant strengthening requires Horn clauses");
      auto clause = *assertion.chc();
      std::vector<tf::Expr> terms;
      for(const auto &atom: clause.body) {
        auto condition = instantiate(problem, _invariants, atom);
        if(!condition->sy_equals(context.Bool.True())) terms.push_back(std::move(condition));
      }
      if(terms.empty()) {
        assertions.push_back(assertion);
      } else {
        terms.insert(terms.begin(), clause.guard);
        clause.guard = context.And(std::move(terms));
        assertions.emplace_back(std::move(clause));
      }
    }
    Problem result(context, problem.predicates(), std::move(assertions), problem.argument_signedness());
    auto strengthened = *analysis;
    strengthened.strengthened = true;
    result.set_preanalysis(std::move(strengthened));
    return result;
  }

  Solution InvariantStrengthening::lift(Solution solution) const {
    // The reduced hypothesis is only constrained on tuples satisfying I.
    // Restore the predicate on its original domain as I and H.
    for(const auto &[symbol, invariant]: _invariants) {
      auto &context = symbol->context();
      if(invariant->sy_equals(context.Bool.True())) continue;
      auto &body = solution.at(symbol);
      if(body->sy_equals(context.Bool.True()) || invariant->sy_equals(context.Bool.False())) {
        body = invariant;
      } else {
        body = context.And(invariant, body);
      }
    }
    return solution;
  }

} // namespace tapis::preprocessing
