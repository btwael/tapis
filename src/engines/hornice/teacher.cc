//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/hornice/teacher.hh"

#include <algorithm>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include "termface/solvers/z3/solver.hh"
#include "tapis/engines/bounds.hh"
#include "tapis/options.hh"
#include "tapis/statistics.hh"
#include "tapis/validation.hh"

namespace tapis::HornICE {

  namespace tf = termface::core;

  //*-- LambdaDefinition
  LambdaDefinition::LambdaDefinition(const Predicate *predicate, tf::Expr body, bool guarded_indices)
      : _predicate(predicate),
        _body(std::move(body)),
        _guarded_indices(guarded_indices) {}

  tf::Expr LambdaDefinition::bounded_body(unsigned long max_size) const {
    // QDT guards every quantified index by 0 <= k < length. Only the bounded
    // search enforces length <= max_size, so only it may expand the quantifiers.
    auto quantified = std::dynamic_pointer_cast<tf::QuantifiedExpr>(_body);
    if(!_guarded_indices || max_size == 0 || !quantified || quantified->quantifier() != tf::Quantifier::forall) {
      return _body;
    }

    // Keep the quantified form if the Cartesian product would be too large.
    const auto &variables = quantified->variables();
    constexpr std::size_t max_instances = 256;
    std::size_t count = 1;
    for(std::size_t i = 0; i < variables.size(); ++i) {
      if(max_size > max_instances / count) {
        return _body;
      }
      count *= max_size;
    }
    auto &context = _body->context();
    std::unordered_map<tf::Expr, tf::Expr> assignments;
    std::vector<tf::Expr> instances;
    instances.reserve(count);
    auto visit = [&](auto &self, std::size_t depth) -> void {
      if(depth == variables.size()) {
        instances.push_back(context.substitute_free_constants(quantified->formula(), assignments));
        return;
      }
      for(unsigned long i = 0; i < max_size; ++i) {
        assignments[variables[depth]] = context.Int.value(std::to_string(i))->expr();
        self(self, depth + 1);
      }
    };
    visit(visit, 0);
    return context.And(std::move(instances));
  }

  namespace {

    //*-- QueryMode
    enum class QueryMode {
      bounded_values,
      bounded_size,
      unbounded
    };

    //*-- Clause instantiation
    tf::Expr conjoin(const tf::Expr &lhs, const tf::Expr &rhs) {
      auto &context = lhs->context();
      if(lhs->sy_equals(context.Bool.False()) || rhs->sy_equals(context.Bool.True())) {
        return lhs;
      }
      if(rhs->sy_equals(context.Bool.False()) || lhs->sy_equals(context.Bool.True())) {
        return rhs;
      }
      return context.And(lhs, rhs);
    }

    // In a bounded query a positive array equality in a guard can be
    // checked cell by cell. Native sized equality otherwise introduces a
    // universal quantifier even for a simple SSA update a' = store(a, i, v).
    tf::Expr bounded_guard(const tf::Expr &guard) {
      auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(guard);
      if(!app) {
        return guard;
      }
      auto &context = guard->context();
      const auto &args = app->arguments();
      if(app->$operator() == context.Bool.operators.And.get()) {
        std::vector<tf::Expr> terms;
        bool changed = false;
        for(const auto &arg: args) {
          changed |= terms.emplace_back(bounded_guard(arg)) != arg;
        }
        return changed ? context.And(std::move(terms)) : guard;
      }
      if(app->$operator() != context.Bool.operators.eq.get() || args.size() != 2 ||
         !args[0]->sort()->is_sized_array()) {
        return guard;
      }
      auto sort = std::static_pointer_cast<tf::SizedArraySort>(args[0]->sort());
      auto fallback = sort->element()->is_bool() ? context.Bool.False() : context.Int.value("0")->expr();
      auto length = context.SizedArray.size(args[0]);
      auto limit = context.Int.value(std::to_string(get_bounds()._max_array_size))->expr();
      std::vector<tf::Expr> terms{context.eq(length, context.SizedArray.size(args[1])), context.le(length, limit)};
      for(unsigned long j = 0; j < get_bounds()._max_array_size; ++j) {
        auto index = context.Int.value(std::to_string(j))->expr();
        terms.push_back(context.eq(context.SizedArray.select(args[0], index, fallback),
                                   context.SizedArray.select(args[1], index, fallback)));
      }
      return context.And(std::move(terms));
    }

    std::pair<tf::Expr, tf::Expr> instantiate(const Problem &problem, const CHCClause &clause,
                                              const Hypothesis &hypothesis, QueryMode mode) {
      auto &context = problem.context();
      auto instance = [&](const tf::Expr &atom, bool antecedent) {
        const auto &predicate = problem.predicate_of(atom);
        const auto &parameters = predicate.parameters();
        const auto &arguments = arguments_of(atom);
        std::unordered_map<tf::Expr, tf::Expr> substitutions;
        for(std::size_t i = 0; i < parameters.size(); ++i) {
          substitutions.emplace(parameters[i], arguments[i]);
        }

        // Certified invariants have already been added to the clause guards.
        const auto &definition = hypothesis.at(&predicate);
        auto body = antecedent && mode != QueryMode::unbounded
                        ? definition.bounded_body(get_bounds()._max_array_size)
                        : definition.body();
        return context.substitute_free_constants(body, std::move(substitutions));
      };

      auto lhs = mode == QueryMode::unbounded ? clause.guard : bounded_guard(clause.guard);
      for(const auto &antecedent: clause.body) {
        lhs = conjoin(lhs, instance(antecedent, true));
      }
      auto rhs = clause.is_query() ? context.Bool.False() : instance(clause.head, false);
      return {lhs, rhs};
    }

    //*-- ClauseQuery
    struct ClauseQuery {
      ClauseQuery(const Problem &problem, QueryMode mode)
          : problem(problem),
            mode(mode),
            context(problem.context()) {}

      const Problem &problem;
      const QueryMode mode;
      tf::Context &context;
      termface::solvers::z3::Solver solver{context};
      std::set<tf::Expr> bounded_arrays;
      std::vector<tf::Expr> elements;

      //*- methods

      void bound_value(const tf::Expr &value, const tf::Expr &bound) {
        elements.push_back(value);
        solver.add(context.le(context.neg(bound), value));
        solver.add(context.le(value, bound));
      }

      void constrain_array(const tf::Expr &array, const tf::Sort &element_type) {
        // Sized arrays carry their own immutable length, so the SSA symbol
        // alone identifies repeated arguments.
        if(!bounded_arrays.insert(array).second) {
          return;
        }
        auto length = context.SizedArray.size(array);
        auto zero = context.Int.value("0")->expr();
        auto limit = context.Int.value(std::to_string(get_bounds()._max_array_size))->expr();
        solver.add(context.le(length, limit));
        if(mode == QueryMode::bounded_values && element_type->is_int()) {
          auto bound = context.Int.value(std::to_string(get_bounds()._max_array_value))->expr();
          for(unsigned long j = 0; j < get_bounds()._max_array_size; ++j) {
            auto index = context.Int.value(std::to_string(j))->expr();
            bound_value(context.SizedArray.select(array, index, zero), bound);
          }
        }
      }

      void constrain(const tf::Expr &atom) {
        const auto &arguments = arguments_of(atom);
        for(const auto &argument: arguments) {
          if(auto sized = std::dynamic_pointer_cast<tf::SizedArraySort>(argument->sort())) {
            constrain_array(argument, sized->element());
          }
        }
      }

      tf::Model counterexample() {
        // Prefer zero for unconstrained cells so successive counterexamples can
        // share concrete datapoints. Keep the last satisfying model on failure.
        auto model = solver.model();
        std::vector<tf::Expr> preferred;
        auto zero = context.Int.value("0");
        for(const auto &element: elements) {
          preferred.push_back(context.eq(element, zero->expr()));
          if(model->eval(element)->equals(zero)) {
            continue;
          }
          get_statistics().smt.queries++;
          if(solver.check(preferred) == tf::CheckResult::sat) {
            model = solver.model();
          } else {
            preferred.pop_back();
          }
        }
        return model;
      }

      bool has_counterexample(const CHCClause &clause, const tf::Expr &lhs, const tf::Expr &rhs) {
#ifndef NDEBUG
        std::cout << "Teacher.check " << (mode == QueryMode::unbounded ? "[Forall N]" : "[Fixed N]") << "? "
                  << context.to_string(lhs) << " => " << context.to_string(rhs) << "\n";
#endif
        // Clause-local arrays may only occur in the guard, outside predicate applications.
        for(const auto &variable: clause.variables) {
          if(variable->sort()->is_sized_array()) {
            auto length = context.SizedArray.size(variable);
            solver.add(context.le(context.Int.value("0")->expr(), length));
          }
        }
        if(mode == QueryMode::unbounded) {
          solver.add(violation(clause, lhs, rhs));
        } else {
          for(const auto &antecedent: clause.body) constrain(antecedent);
          if(!clause.is_query()) constrain(clause.head);
          solver.add(context.Not(context.implies(lhs, rhs)));
        }
        auto result = solver.check();
        get_statistics().smt.queries++;
        if(result == tf::CheckResult::unknown) {
          throw SolverUnknown(mode == QueryMode::unbounded ? "unbounded Horn clause" : "bounded Horn clause");
        }
        return result == tf::CheckResult::sat;
      }
    };

    //*-- Model extraction
    tf::Value scalar_value(const tf::Model &model, const tf::Expr &expr) {
      auto value = model->eval(expr);
      if((expr->sort()->is_bool() && value->is_bool()) || (expr->sort()->is_int() && value->is_int())) {
        return value;
      }
      throw tf::ModelEvaluationError("Unexpected scalar value in a counterexample");
    }

    const Datapoint *extract(const Problem &problem, const tf::Expr &atom, const tf::Model &model,
                             DatapointManager &datapoints) try {
      const auto &predicate = problem.predicate_of(atom);
      const auto &parameters = predicate.parameters();
      const auto &arguments = arguments_of(atom);
      auto &context = problem.context();
      DatapointValues values;

      for(std::size_t i = 0; i < parameters.size(); ++i) {
        const auto &parameter = parameters[i];
        const auto &argument = arguments[i];
        if(parameter->sort()->is_sized_array()) {
          auto array = std::dynamic_pointer_cast<tf::SizedArrayValue>(model->eval(argument));
          if(!array) {
            throw tf::ModelEvaluationError("Expected a sized array in a counterexample");
          }
          values.scalars.emplace(predicate.length(i), context.Int.value(std::to_string(array->size())));
          values.arrays.emplace(parameter, array->elements());
        } else {
          values.scalars.emplace(parameter, scalar_value(model, argument));
        }
      }
      return datapoints.get_datapoint(&predicate, values);
    } catch(const tf::ModelEvaluationError &error) {
      throw SolverUnknown(error.what());
    }

  }

  //*-- Teacher
  Teacher::Teacher(const Problem &problem, DatapointManager &datapoints)
      : _problem(problem),
        _datapoints(datapoints) {
    for(const auto &predicate: _problem.predicates()) {
      for(const auto &parameter: predicate.parameters()) {
        if(parameter->sort()->is_array()) {
          throw std::invalid_argument("HornICE requires SizedArray parameters in " + predicate.name());
        }
      }
    }
    for(const auto &assertion: _problem.assertions()) {
      if(!assertion.chc()) {
        throw std::invalid_argument("HornICE requires constrained Horn clauses");
      }
    }
  }

  DatapointConstraints Teacher::check(const Hypothesis &hypothesis) {
    while(true) {
      if(get_options().ice.qdt.bounded_data_values) {
        auto counterexamples = _check(hypothesis, true);
        if(!counterexamples.empty()) {
          return counterexamples;
        }
      }

      auto res = _check(hypothesis, false);
      if(!res.empty()) {
        if(get_options().ice.qdt.bounded_data_values) {
          get_bounds()._max_array_value++;
          continue;
        }
        return res;
      }

      if(_is_inductive(hypothesis)) {
        return res;
      }
#ifndef NDEBUG
      std::cout << "=======" << get_bounds()._max_array_size << "\n";
#endif
      get_bounds()._max_array_size++;
    }
  }

  const DatapointConstraint *Teacher::_check(const CHCClause &clause, const Hypothesis &hypothesis, bool bound_values) {
    auto mode = bound_values ? QueryMode::bounded_values : QueryMode::bounded_size;
    auto [lhs, rhs] = instantiate(_problem, clause, hypothesis, mode);
    auto &context = _problem.context();
    if(rhs->sy_equals(context.Bool.True()) || lhs->sy_equals(context.Bool.False())) {
      return nullptr;
    }
    ClauseQuery query(_problem, mode);
    if(!query.has_counterexample(clause, lhs, rhs)) {
      return nullptr;
    }

    auto model = query.counterexample();
    Datapoints antecedents;
    const Datapoint *consequent = nullptr;
    for(const auto &antecedent: clause.body) {
      antecedents.push_back(extract(_problem, antecedent, model, _datapoints));
    }
    if(!clause.is_query()) {
      consequent = extract(_problem, clause.head, model, _datapoints);
    }
#ifndef NDEBUG
    std::cout << "    - ";
    if(!antecedents.empty()) {
      for(std::size_t i = 0; i < antecedents.size(); ++i) {
        if(i) {
          std::cout << ", ";
        }
        std::cout << antecedents[i]->hash();
      }
    } else {
      std::cout << "true";
    }
    std::cout << " => ";
    if(consequent != nullptr) {
      std::cout << consequent->hash() << "\n";
    } else {
      std::cout << "false" << "\n";
    }
#endif
    return _datapoints.get_implication(std::move(antecedents), consequent);
  }

  DatapointConstraints Teacher::_check(const Hypothesis &hypothesis, bool bound_values) {
    DatapointConstraints counterexamples;
    for(const auto &assertion: _problem.assertions()) {
      auto cex = _check(*assertion.chc(), hypothesis, bound_values);
      if(cex != nullptr) {
        counterexamples.push_back(cex);
        if(!get_options().ice.teacher.multiple_counterexamples) {
          return counterexamples;
        }
      }
    }
    return counterexamples;
  }

  bool Teacher::_is_inductive(const Hypothesis &hypothesis) {
    for(const auto &assertion: _problem.assertions()) {
      const auto &clause = *assertion.chc();
      auto [lhs, rhs] = instantiate(_problem, clause, hypothesis, QueryMode::unbounded);
      ClauseQuery query(_problem, QueryMode::unbounded);
      if(query.has_counterexample(clause, lhs, rhs)) {
        return false;
      }
    }
    return true;
  }

}
