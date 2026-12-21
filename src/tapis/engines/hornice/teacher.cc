//
// Copyright (c) 2022 Wael-Amine Boutglay
//

#include "tapis/engines/hornice/teacher.hh"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>
#include "termface/core/context.hh"
#include "termface/solvers/z3/solver.hh"
#include "hcvc/logic/termface.hh"
#include "tapis/engines/bounds.hh"
#include "tapis/engines/options.hh"
#include "tapis/engines/outputs.hh"
#include "tapis/engines/statistics.hh"

namespace tapis::HornICE {

  //*-- LambdaDefinition
  LambdaDefinition::LambdaDefinition(const hcvc::Predicate *predicate, hcvc::Expr body, bool guarded_indices)
      : _predicate(predicate),
        _body(std::move(body)),
        _guarded_indices(guarded_indices) {}

  hcvc::Expr LambdaDefinition::bounded_body(unsigned long max_size) const {
    // QDT guards every quantified index by 0 <= k < length. Only the bounded
    // search enforces length <= max_size, so only it may expand the quantifiers.
    auto quantified = std::dynamic_pointer_cast<hcvc::QuantifiedFormula>(_body);
    if(!_guarded_indices || max_size == 0 || quantified.get() == nullptr ||
       quantified->quantifier_kind() != hcvc::Quantifier::ForAll) {
      return _body;
    }

    // Keep the quantified form if the Cartesian product would be too large.
    const auto &variables = quantified->quantifiers();
    constexpr std::size_t max_instances = 256;
    std::size_t count = 1;
    for(std::size_t i = 0; i < variables.size(); ++i) {
      if(max_size > max_instances / count) {
        return _body;
      }
      count *= max_size;
    }
    auto &context = _body->context();
    std::map<hcvc::Expr, hcvc::Expr> assignments;
    std::vector<hcvc::Expr> instances;
    instances.reserve(count);
    auto visit = [&](auto &self, std::size_t depth) -> void {
      if(depth == variables.size()) {
        instances.push_back(hcvc::substitute(quantified->formula(), assignments));
        return;
      }
      auto variable = variables[depth];
      for(unsigned long i = 0; i < max_size; ++i) {
        assignments[variable] = hcvc::IntegerLiteral::get(std::to_string(i), variable->type(), context);
        self(self, depth + 1);
      }
    };
    visit(visit, 0);
    return context.apply("and", instances);
  }

  namespace {

    //*-- QueryMode
    enum class QueryMode {
      bounded_values,
      bounded_size,
      unbounded
    };

    //*-- ClauseQuery
    struct ClauseQuery {
      explicit ClauseQuery(QueryMode mode)
          : mode(mode) {}

      const QueryMode mode;
      termface::core::Context context;
      hcvc::Termface translator{context};
      termface::solvers::z3::Solver solver{context};
      std::set<std::pair<termface::core::Expr, termface::core::Expr>> bounded_arrays;
      std::vector<termface::core::Expr> elements;

      //*- methods

      void constrain_array(const termface::core::Expr &array, const termface::core::Expr &length,
                           const hcvc::Type *element_type) {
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

      void constrain(const hcvc::Expr &expr) {
        auto application = std::static_pointer_cast<hcvc::PredicateApplication>(expr);
        const auto &parameters = application->predicate()->parameters();
        const auto &arguments = application->arguments();
        auto zero = context.Int.value("0")->expr();
        for(std::size_t i = 0; i < parameters.size(); ++i) {
          auto type = arguments[i]->type();
          if(auto array = dynamic_cast<const hcvc::ArrayType *>(type)) {
            auto it = std::find(parameters.begin(), parameters.end(), parameters[i]->size_variable());
            if(it == parameters.end()) {
              throw std::logic_error("Missing array length parameter");
            }
            auto length = translator.encode(arguments[it - parameters.begin()]);
            solver.add(context.gt(length, zero));
            if(mode != QueryMode::unbounded) {
              constrain_array(translator.encode(arguments[i]), length, array->element_type());
            }
          } else if(auto integer = dynamic_cast<const hcvc::IntType *>(type)) {
            if(integer->signedness() == hcvc::Signedness::Unsigned) {
              solver.add(context.ge(translator.encode(arguments[i]), zero));
            }
          }
        }
      }

      termface::core::Model counterexample() {
        // Prefer zero for unconstrained cells so successive counterexamples can
        // share concrete datapoints. Keep the last satisfying model on failure.
        auto model = solver.model();
        std::vector<termface::core::Expr> preferred;
        auto zero = context.Int.value("0");
        for(const auto &element: elements) {
          preferred.push_back(context.eq(element, zero->expr()));
          if(model->eval(element)->equals(zero)) {
            continue;
          }
          get_statistics().smt.queries++;
          if(solver.check(preferred) == termface::core::CheckResult::sat) {
            model = solver.model();
          } else {
            preferred.pop_back();
          }
        }
        return model;
      }

      bool has_counterexample(const hcvc::Clause *clause, const hcvc::Expr &lhs, const hcvc::Expr &rhs) {
        for(const auto &antecedent: clause->antecedent_preds()) {
          constrain(antecedent);
        }
        if(clause->consequent()) {
          constrain(*clause->consequent());
        }
        auto implication = context.implies(translator.encode(lhs), translator.encode(rhs));
        solver.add(context.Not(implication));
        auto result = solver.check();
        get_statistics().smt.queries++;
        if(result == termface::core::CheckResult::unknown) {
          throw SolverUnknown(mode == QueryMode::unbounded ? "unbounded Horn clause" : "bounded Horn clause");
        }
        return result == termface::core::CheckResult::sat;
      }
    };

    //*-- Model extraction
    hcvc::Expr scalar_literal(const termface::core::Value &value, const hcvc::Type *type) {
      auto &context = type->context();
      if(type->is_bool() && value->is_bool()) {
        auto boolean = std::static_pointer_cast<termface::core::BoolValue>(value);
        return boolean->value() ? context.get_true() : context.get_false();
      }
      if(type->is_int() && value->is_int()) {
        auto integer = std::static_pointer_cast<termface::core::IntValue>(value);
        return hcvc::IntegerLiteral::get(integer->value(), type, context);
      }
      throw termface::core::ModelEvaluationError("Unexpected scalar value in a counterexample");
    }

    const Datapoint *extract(const std::shared_ptr<hcvc::PredicateApplication> &application,
                             const termface::core::Model &model, hcvc::Termface &translator,
                             DatapointManager &datapoints) try {
      const auto &parameters = application->predicate()->parameters();
      const auto &arguments = application->arguments();
      DatapointValues values;

      // Resolve all lengths before reading arrays, regardless of parameter order.
      for(std::size_t i = 0; i < parameters.size(); ++i) {
        auto parameter = parameters[i];
        if(!parameter->type()->is_array()) {
          auto value = model->eval(translator.encode(arguments[i]));
          values[parameter] = scalar_literal(value, parameter->type());
        }
      }

      for(std::size_t i = 0; i < parameters.size(); ++i) {
        auto parameter = parameters[i];
        auto type = dynamic_cast<const hcvc::ArrayType *>(parameter->type());
        if(!type) {
          continue;
        }
        auto length = std::static_pointer_cast<hcvc::IntegerLiteral>(values.at(parameter->size_variable()));
        auto size = std::stoul(length->value());
        auto array = translator.encode(arguments[i]);
        auto &context = model->context();
        std::vector<hcvc::Expr> elements;
        elements.reserve(size);
        for(unsigned long j = 0; j < size; ++j) {
          auto index = context.Int.value(std::to_string(j))->expr();
          auto element = model->eval(context.select(array, index));
          elements.push_back(scalar_literal(element, type->element_type()));
        }
        values[parameter] = hcvc::ArrayLiteral::get(std::move(elements), type, application->context());
      }
      return datapoints.get_datapoint(application->predicate(), values);
    } catch(const termface::core::ModelEvaluationError &error) {
      throw SolverUnknown(error.what());
    }

  }

  //*-- Teacher
  Teacher::Teacher(const hcvc::ClauseSet &clauses, DatapointManager &datapoints)
      : _clauses(clauses.to_set()),
        _datapoints(datapoints) {}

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

      auto hp = hypothesis;
      for(auto &[p, h]: hp) {
        h._body = h._body && get_outputs().preanalysis_invariants.at(p);
      }
      if(_is_inductive(hp)) {
        return res;
      }
#ifndef NDEBUG
      std::cout << "=======" << get_bounds()._max_array_size << "\n";
#endif
      get_bounds()._max_array_size++;
    }
  }

  const DatapointConstraint *Teacher::_check(const hcvc::Clause *clause, const Hypothesis &hypothesis,
                                             bool bound_values) {
    auto lhs = clause->phi_expr();
    auto rhs = clause->context().get_false();
    for(const auto &antecedent: clause->antecedent_preds()) {
      auto casted = std::dynamic_pointer_cast<hcvc::PredicateApplication>(antecedent);
      std::map<hcvc::Expr, hcvc::Expr> sub_map;
      for(unsigned long i = 0, size = casted->predicate()->parameters().size(); i < size; i++) {
        auto param = casted->predicate()->parameters()[i];
        sub_map[hcvc::VariableConstant::create(param, 0, casted->context())] = casted->arguments()[i];
      }
      auto body = hypothesis.at(casted->predicate()).bounded_body(get_bounds()._max_array_size);
      lhs = lhs && hcvc::substitute(body, sub_map);
      if(get_options().absint.perform) {
        lhs = lhs && hcvc::substitute(get_outputs().preanalysis_invariants.at(casted->predicate()), sub_map);
      }
    }
    if(clause->consequent()) {
      auto casted = std::dynamic_pointer_cast<hcvc::PredicateApplication>(*clause->consequent());
      std::map<hcvc::Expr, hcvc::Expr> sub_map;
      for(unsigned long i = 0, size = casted->predicate()->parameters().size(); i < size; i++) {
        auto param = casted->predicate()->parameters()[i];
        sub_map[hcvc::VariableConstant::create(param, 0, casted->context())] = casted->arguments()[i];
      }
      rhs = hcvc::substitute(hypothesis.at(casted->predicate()).body(), sub_map);
    }
    if(hcvc::is_true(rhs) || hcvc::is_false(lhs)) {
      return nullptr;
    }
#ifndef NDEBUG
    std::cout << "Teacher.check [Fixed N]? " << lhs << " => " << rhs << "\n";
#endif
    ClauseQuery query(bound_values ? QueryMode::bounded_values : QueryMode::bounded_size);
    if(!query.has_counterexample(clause, lhs, rhs)) {
      return nullptr;
    }

    auto model = query.counterexample();
    Datapoints antecedents;
    const Datapoint *consequent = nullptr;
    for(const auto &antecedent: clause->antecedent_preds()) {
      auto casted = std::dynamic_pointer_cast<hcvc::PredicateApplication>(antecedent);
      antecedents.push_back(extract(casted, model, query.translator, _datapoints));
    }
    if(clause->consequent()) {
      auto casted = std::dynamic_pointer_cast<hcvc::PredicateApplication>(*clause->consequent());
      consequent = extract(casted, model, query.translator, _datapoints);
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
    for(const auto clause: _clauses) {
      auto cex = _check(clause, hypothesis, bound_values);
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
    for(const auto clause: _clauses) {
      auto lhs = clause->phi_expr();
      auto rhs = clause->context().get_false();
      for(const auto &antecedent: clause->antecedent_preds()) {
        auto casted = std::dynamic_pointer_cast<hcvc::PredicateApplication>(antecedent);
        std::map<hcvc::Expr, hcvc::Expr> sub_map;
        for(unsigned long i = 0, size = casted->predicate()->parameters().size(); i < size; i++) {
          auto param = casted->predicate()->parameters()[i];
          sub_map[hcvc::VariableConstant::create(param, 0, casted->context())] = casted->arguments()[i];
        }
        lhs = lhs && hcvc::substitute(hypothesis.at(casted->predicate()).body(), sub_map);
      }
      if(clause->consequent()) {
        auto casted = std::dynamic_pointer_cast<hcvc::PredicateApplication>(*clause->consequent());
        std::map<hcvc::Expr, hcvc::Expr> sub_map;
        for(unsigned long i = 0, size = casted->predicate()->parameters().size(); i < size; i++) {
          auto param = casted->predicate()->parameters()[i];
          sub_map[hcvc::VariableConstant::create(param, 0, casted->context())] = casted->arguments()[i];
        }
        rhs = hcvc::substitute(hypothesis.at(casted->predicate()).body(), sub_map);
      }
#ifndef NDEBUG
      std::cout << "Teacher.check [Forall N]? " << lhs << " => " << rhs << "\n";
#endif
      ClauseQuery query(QueryMode::unbounded);
      if(query.has_counterexample(clause, lhs, rhs)) {
        return false;
      }
    }
    return true;
  }

}
