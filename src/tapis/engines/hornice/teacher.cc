//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/hornice/teacher.hh"

#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include "termface/solvers/z3/solver.hh"
#include "tapis/engines/bounds.hh"
#include "tapis/engines/options.hh"
#include "tapis/engines/statistics.hh"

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

        // Bounded search expands guarded indices and assumes the preanalysis
        // invariant only in the body. Inductiveness checks it on both sides.
        const auto &definition = hypothesis.at(&predicate);
        auto body = antecedent && mode != QueryMode::unbounded
                        ? definition.bounded_body(get_bounds()._max_array_size)
                        : definition.body();
        if((antecedent || mode == QueryMode::unbounded) && problem.preanalysis()) {
          body = conjoin(body, problem.preanalysis()->invariants.at(predicate.symbol()));
        }
        return context.substitute_free_constants(body, std::move(substitutions));
      };

      auto lhs = clause.guard;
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
      std::set<std::pair<tf::Expr, tf::Expr>> bounded_arrays;
      std::vector<tf::Expr> elements;

      //*- methods

      void constrain_array(const tf::Expr &array, const tf::Expr &length, const tf::Sort &element_type) {
        // The same SSA array can occur in multiple predicate applications.
        if(!bounded_arrays.emplace(array, length).second) {
          return;
        }
        auto limit = context.Int.value(std::to_string(get_bounds()._max_array_size))->expr();
        solver.add(context.le(length, limit));
        if(element_type->is_bool()) {
          return;
        }

        // A store chain over a constant array enforces zero outside [0, length)
        // without adding a universal quantifier to the bounded search.
        auto zero = context.Int.value("0")->expr();
        auto bound = context.Int.value(std::to_string(get_bounds()._max_array_value))->expr();
        auto contents = context.Array.constant(context.Int.sort(), zero);
        for(unsigned long j = 0; j < get_bounds()._max_array_size; ++j) {
          auto index = context.Int.value(std::to_string(j))->expr();
          auto value = context.fresh_constant("!element", context.Int.sort());
          if(mode == QueryMode::bounded_values) {
            elements.push_back(value);
            solver.add(context.le(context.neg(bound), value));
            solver.add(context.le(value, bound));
          }
          contents = context.store(contents, index, context.ite(context.lt(index, length), value, zero));
        }
        solver.add(context.eq(array, contents));
      }

      void constrain(const tf::Expr &atom) {
        const auto &predicate = problem.predicate_of(atom);
        const auto &arguments = arguments_of(atom);
        auto zero = context.Int.value("0")->expr();
        for(std::size_t i = 0; i < arguments.size(); ++i) {
          auto sort = arguments[i]->sort();
          if(auto array = std::dynamic_pointer_cast<tf::ArraySort>(sort)) {
            auto position = predicate.parameter_info(i).size_parameter;
            if(!position) {
              throw std::logic_error("Missing array length parameter");
            }
            const auto &length = arguments.at(*position);
            solver.add(context.gt(length, zero));
            if(mode != QueryMode::unbounded) {
              constrain_array(arguments[i], length, array->element());
            }
          } else if(sort->is_int() && problem.is_unsigned_argument(atom, i)) {
            solver.add(context.ge(arguments[i], zero));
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
        for(const auto &antecedent: clause.body) {
          constrain(antecedent);
        }
        if(!clause.is_query()) {
          constrain(clause.head);
        }
        solver.add(context.Not(context.implies(lhs, rhs)));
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
      DatapointValues values;

      // Resolve all lengths before reading arrays, regardless of parameter order.
      for(std::size_t i = 0; i < parameters.size(); ++i) {
        if(!parameters[i]->sort()->is_array()) {
          values.scalars.emplace(parameters[i], scalar_value(model, arguments[i]));
        }
      }

      auto &context = problem.context();
      for(std::size_t i = 0; i < parameters.size(); ++i) {
        if(!parameters[i]->sort()->is_array()) {
          continue;
        }
        auto position = predicate.parameter_info(i).size_parameter.value();
        auto length = std::static_pointer_cast<tf::IntValue>(values.scalars.at(parameters.at(position)));
        auto size = std::stoul(length->value());
        auto &elements = values.arrays[parameters[i]];
        elements.reserve(size);
        for(unsigned long j = 0; j < size; ++j) {
          auto index = context.Int.value(std::to_string(j))->expr();
          elements.push_back(scalar_value(model, context.select(arguments[i], index)));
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
