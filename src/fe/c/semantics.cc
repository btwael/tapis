//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/fe/c/frontend.hh"

#include <unordered_set>

namespace tapis::fe::c {

  //*-- with_domain_constraints()
  Problem with_domain_constraints(const Problem &problem) {
    auto &context = problem.context();
    auto zero = context.Int.value("0")->expr();
    std::vector<Assertion> assertions;
    for(const auto &assertion: problem.assertions()) {
      auto clause = assertion.chc().value();
      if(clause.guard->sy_equals(context.Bool.False())) {
        assertions.push_back(assertion);
        continue;
      }

      // Conditions belong to the original occurrences, even if a rewrite
      // later projects out the argument or eliminates the entire predicate.
      std::vector<termface::core::Expr> conditions;
      std::unordered_set<termface::core::Expr> constrained;
      auto constrain = [&](const termface::core::Expr &atom) {
        const auto &arguments = arguments_of(atom);
        for(std::size_t i = 0; i < arguments.size(); ++i) {
          const auto &argument = arguments[i];
          if(argument->sort()->is_sized_array()) {
            if(constrained.insert(argument).second) {
              conditions.push_back(context.gt(context.SizedArray.size(argument), zero));
            }
          } else if(argument->sort()->is_int() && problem.is_unsigned_argument(atom, i) &&
                    constrained.insert(argument).second) {
            conditions.push_back(context.ge(argument, zero));
          }
        }
      };
      for(const auto &atom: clause.body) constrain(atom);
      if(!clause.is_query()) constrain(clause.head);
      for(const auto &variable: clause.variables) {
        if(variable->sort()->is_sized_array() && !constrained.contains(variable)) {
          conditions.push_back(context.ge(context.SizedArray.size(variable), zero));
        }
      }
      if(conditions.empty()) {
        assertions.push_back(assertion);
      } else {
        if(!clause.guard->sy_equals(context.Bool.True())) conditions.push_back(clause.guard);
        clause.guard = conditions.size() == 1 ? conditions.front() : context.And(std::move(conditions));
        assertions.emplace_back(std::move(clause));
      }
    }
    return Problem(context, problem.predicates(), std::move(assertions), problem.argument_signedness());
  }

} // namespace tapis::fe::c
