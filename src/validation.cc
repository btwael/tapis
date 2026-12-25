//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/validation.hh"

#include <algorithm>
#include <stdexcept>
#include "termface/z3.hh"
#include "tapis/aggregation/encoding.hh"
#include "variables.hh"

namespace tapis {

  namespace tf = termface::core;

  namespace {

    // At an inductiveness check the free SSA variables are existential:
    // search for a model of lhs and not rhs. Inline definitions only from
    // positive conjuncts, including in the side conditions on arguments.
    void inline_arrays(const CHCClause &clause, std::vector<tf::Expr> &terms) {
      auto &context = clause.guard->context();
      for(auto &term: terms) {
        auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(term);
        if(!app || app->$operator() != context.Bool.operators.eq.get() || app->arguments().size() != 2) { continue; }
        auto variable = app->arguments()[0], value = app->arguments()[1];
        if(!variable->sort()->is_sized_array()) { continue; }
        if(!variable->is_constant()) { std::swap(variable, value); }
        if(std::find(clause.variables.begin(), clause.variables.end(), variable) == clause.variables.end()) {
          continue;
        }
        if(variable == value) {
          term = context.Bool.True();
          continue;
        }
        // Check after each substitution so indirect cycles remain equations.
        if(symbols::free_variables(value).contains(variable)) { continue; }
        term = context.Bool.True();
        for(auto &other: terms) { other = context.substitute_free_constants(other, {{variable, value}}); }
      }
    }

  } // namespace

  //*-- violation()
  tf::Expr violation(const CHCClause &clause, const tf::Expr &lhs, const tf::Expr &rhs) {
    auto &context = clause.guard->context();
    if(std::none_of(clause.variables.begin(), clause.variables.end(),
                    [](const auto &variable) { return variable->sort()->is_sized_array(); })) {
      return context.Not(context.implies(lhs, rhs));
    }
    std::vector<tf::Expr> terms;
    auto collect = [&](auto &self, const tf::Expr &term) -> void {
      auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(term);
      if(app && app->$operator() == context.Bool.operators.And.get()) {
        for(const auto &argument: app->arguments()) self(self, argument);
      } else {
        terms.push_back(term);
      }
    };
    collect(collect, lhs);
    terms.push_back(context.Not(rhs));
    inline_arrays(clause, terms);
    return context.And(std::move(terms));
  }

  //*-- validate_solution()
  Validation validate_solution(const Problem &problem, const Solution &solution, unsigned timeout_ms,
                               bool queries_only) {
    // A clause-local constant must never escape into a learned interpretation.
    if(solution.size() != problem.predicates().size()) return Validation::invalid;
    for(const auto &predicate: problem.predicates()) {
      auto found = solution.find(predicate.symbol());
      if(found == solution.end() || !predicate.accepts_definition(found->second)) return Validation::invalid;
    }

    auto &context = problem.context();
    termface::Z3Solver solver(context);
    solver.set_timeout(timeout_ms);
    for(const auto &assertion: problem.assertions()) {
      if(!assertion.chc()) throw std::invalid_argument("Solution validation requires Horn clauses");
      const auto &clause = *assertion.chc();
      if(queries_only && !clause.is_query()) continue;
      auto head = clause.is_query() ? context.Bool.False() : instantiate(problem, solution, clause.head);
      if(head->sy_equals(context.Bool.True()) || clause.guard->sy_equals(context.Bool.False())) continue;
      std::vector<tf::Expr> conditions{clause.guard};
      for(const auto &atom: clause.body) conditions.push_back(instantiate(problem, solution, atom));
      auto lhs = conditions.size() == 1 ? conditions.front() : context.And(std::move(conditions));
      solver.reset();
      auto result = aggregation::check(solver, violation(clause, lhs, head));
      if(result == tf::CheckResult::sat) return Validation::invalid;
      if(result == tf::CheckResult::unknown) return Validation::unknown;
    }
    return Validation::valid;
  }

} // namespace tapis
