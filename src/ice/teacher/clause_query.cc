//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/ice/teacher/clause_query.hh"

#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include "tapis/aggregation/encoding.hh"
#include "tapis/statistics.hh"
#include "tapis/validation.hh"

namespace tapis::ice {

  namespace tf = termface::core;

  namespace {

    //*-- SolverScope
    class SolverScope {
    public:
      explicit SolverScope(tf::Solver &solver) : _solver(solver) { _solver.push(); }

      SolverScope(const SolverScope &) = delete;

      SolverScope &operator=(const SolverScope &) = delete;

      ~SolverScope() { _solver.pop(); }

    private:
      tf::Solver &_solver;
    };

    tf::Expr conjoin(const tf::Expr &lhs, const tf::Expr &rhs) {
      auto &context = lhs->context();
      if(lhs->sy_equals(context.Bool.False()) || rhs->sy_equals(context.Bool.True())) { return lhs; }
      if(rhs->sy_equals(context.Bool.False()) || lhs->sy_equals(context.Bool.True())) { return rhs; }
      return context.And(lhs, rhs);
    }

    // In a bounded query a positive array equality in a guard can be
    // checked cell by cell. Native sized equality otherwise introduces a
    // universal quantifier even for a simple SSA update a' = store(a, i, v).
    tf::Expr bounded_guard(const tf::Expr &guard, unsigned long max_size) {
      auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(guard);
      if(!app) { return guard; }
      auto &context = guard->context();
      const auto &args = app->arguments();
      if(app->$operator() == context.Bool.operators.And.get()) {
        std::vector<tf::Expr> terms;
        bool changed = false;
        for(const auto &arg: args) { changed |= terms.emplace_back(bounded_guard(arg, max_size)) != arg; }
        return changed ? context.And(std::move(terms)) : guard;
      }
      if(app->$operator() != context.Bool.operators.eq.get() || args.size() != 2 ||
         !args[0]->sort()->is_sized_array()) {
        return guard;
      }
      auto sort = std::static_pointer_cast<tf::SizedArraySort>(args[0]->sort());
      auto fallback = sort->element()->is_bool() ? context.Bool.False() : context.Int.value("0")->expr();
      auto length = context.SizedArray.size(args[0]);
      auto limit = context.Int.value(std::to_string(max_size))->expr();
      std::vector<tf::Expr> terms{context.eq(length, context.SizedArray.size(args[1])), context.le(length, limit)};
      for(unsigned long j = 0; j < max_size; ++j) {
        auto index = context.Int.value(std::to_string(j))->expr();
        terms.push_back(context.eq(context.SizedArray.select(args[0], index, fallback),
                                   context.SizedArray.select(args[1], index, fallback)));
      }
      return context.And(std::move(terms));
    }

  } // namespace

  //*-- ClauseQuery
  ClauseQuery::ClauseQuery(const Problem &problem, const Hypothesis &hypothesis, const SearchBounds &bounds,
                           tf::Solver &solver)
      : _problem(problem), _hypothesis(hypothesis), _bounds(bounds), _solver(solver) {}

  tf::Expr ClauseQuery::_instantiate(const tf::Expr &atom, QueryMode mode, tf::Quantifier expand) {
    const auto &predicate = _problem.predicate_of(atom);
    const auto &definition = _hypothesis.at(&predicate);
    if(mode == QueryMode::unbounded || !definition.guarded_indices()) {
      return predicate.instantiate(definition.body(), atom);
    }

    auto &cache = expand == tf::Quantifier::forall ? _bounded_antecedents : _bounded_heads;
    auto [it, inserted] = cache.try_emplace(&predicate);
    if(inserted) { it->second = definition.bounded_body(_bounds.max_size, expand); }
    return predicate.instantiate(it->second, atom);
  }

  void ClauseQuery::_constrain(const tf::Expr &atom, QueryMode mode) {
    auto &context = _problem.context();
    for(const auto &argument: arguments_of(atom)) {
      auto sort = std::dynamic_pointer_cast<tf::SizedArraySort>(argument->sort());
      if(!sort || !_arrays.insert(argument).second) { continue; }
      auto length = context.SizedArray.size(argument);
      auto limit = context.Int.value(std::to_string(_bounds.max_size))->expr();
      _solver.add(context.le(length, limit));
      if(mode != QueryMode::bounded_values || !sort->element()->is_int()) { continue; }

      auto bound = context.Int.value(std::to_string(_bounds.max_value))->expr();
      auto zero = context.Int.value("0")->expr();
      for(unsigned long i = 0; i < _bounds.max_size; ++i) {
        auto index = context.Int.value(std::to_string(i))->expr();
        auto value = context.SizedArray.select(argument, index, zero);
        _elements.push_back(value);
        _solver.add(context.le(context.neg(bound), value));
        _solver.add(context.le(value, bound));
      }
    }
  }

  tf::CheckResult ClauseQuery::check(const CHCClause &clause, QueryMode mode, tf::Model *model) {
    auto &context = _problem.context();
    const bool bounded = mode != QueryMode::unbounded;
    if(model) {
      if(!bounded) { throw std::invalid_argument("Cannot extract an inlined counterexample"); }
      model->reset();
    }
    // A counterexample satisfies the body and negates the head. Expand only
    // quantifiers that become universal in this query.
    auto rhs = clause.is_query() ? context.Bool.False() : _instantiate(clause.head, mode, tf::Quantifier::exists);
    if(rhs->sy_equals(context.Bool.True())) { return tf::CheckResult::unsat; }
    auto lhs = bounded ? bounded_guard(clause.guard, _bounds.max_size) : clause.guard;
    for(const auto &atom: clause.body) { lhs = conjoin(lhs, _instantiate(atom, mode, tf::Quantifier::forall)); }
    if(lhs->sy_equals(context.Bool.False())) { return tf::CheckResult::unsat; }

#ifndef NDEBUG
    std::cout << "Teacher.check " << (bounded ? "[Fixed N]" : "[Forall N]") << "? " << context.to_string(lhs) << " => "
              << context.to_string(rhs) << "\n";
#endif
    SolverScope scope(_solver);
    _arrays.clear();
    _elements.clear();
    // Clause-local arrays may only occur in the guard, outside predicate applications.
    for(const auto &variable: clause.variables) {
      if(variable->sort()->is_sized_array()) {
        auto length = context.SizedArray.size(variable);
        _solver.add(context.le(context.Int.value("0")->expr(), length));
      }
    }
    if(bounded) {
      for(const auto &atom: clause.body) { _constrain(atom, mode); }
      if(!clause.is_query()) { _constrain(clause.head, mode); }
      _solver.add(aggregation::bounded(context.Not(context.implies(lhs, rhs)), _bounds.max_size));
    } else {
      return aggregation::check(_solver, violation(clause, lhs, rhs), &get_statistics().smt.queries);
    }
    ++get_statistics().smt.queries;
    auto result = _solver.check();
    if(model && result == tf::CheckResult::sat) { *model = _counterexample(); }
    return result;
  }

  tf::Model ClauseQuery::_counterexample() {
    // Prefer zero for unconstrained cells to share datapoints. If a preference
    // fails, keep the previous satisfying model and its successful assumptions.
    auto &context = _problem.context();
    auto model = _solver.model();
    std::vector<tf::Expr> preferred;
    auto zero = context.Int.value("0");
    for(const auto &element: _elements) {
      preferred.push_back(context.eq(element, zero->expr()));
      if(model->eval(element)->equals(zero)) { continue; }
      ++get_statistics().smt.queries;
      if(_solver.check(preferred) == tf::CheckResult::sat) {
        model = _solver.model();
      } else {
        preferred.pop_back();
      }
    }
    return model;
  }

} // namespace tapis::ice
