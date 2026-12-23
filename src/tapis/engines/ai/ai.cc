//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/ai/ai.hh"

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include "apron.hh"

namespace tapis::ai {

  namespace tf = termface::core;

  namespace {

    using Variables = std::unordered_map<tf::Expr, std::size_t>;
    using Predicates = std::unordered_map<const Predicate *, std::size_t>;

    bool tracked_integer(const Predicate &predicate, std::size_t position) {
      return predicate.parameters()[position]->sort()->is_int() &&
             is_index_candidate(predicate.parameter_buckets()[position]);
    }

    bool is_scalar(const numeric::LinearForm &form) {
      return std::all_of(form.begin(), form.end() - 1, [](const auto &coefficient) {
        return coefficient == 0;
      });
    }

    // A sized array contributes its length. Key the dimension by array identity
    // so separately constructed size(a) terms refer to the same local variable.
    // An empty form denotes an unsupported term. Drop its entire comparison.
    numeric::LinearForm linearize(const tf::Expr &term, const Variables &variables, std::size_t dimensions) {
      if(!term->sort()->is_int() && !term->sort()->is_sized_array()) {
        return {};
      }
      if(auto it = variables.find(term); it != variables.end()) {
        numeric::LinearForm form(dimensions + 1);
        form[it->second] = 1;
        return form;
      }
      if(auto literal = std::dynamic_pointer_cast<tf::Literal>(term)) {
        numeric::LinearForm form(dimensions + 1);
        if(auto array = std::dynamic_pointer_cast<tf::SizedArrayValue>(literal->value())) {
          form.back() = array->size();
          return form;
        }
        auto value = std::static_pointer_cast<tf::IntValue>(literal->value());
        if(form.back().set_str(value->value(), 10) != 0) {
          return {};
        }
        return form;
      }

      auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(term);
      if(!app || app->arguments().empty()) {
        return {};
      }
      auto op = app->$operator();
      const auto &arrays = term->context().SizedArray.operators;
      if(op == arrays.size.get() || op == arrays.store.get()) {
        // A store preserves the length even when the index is out of bounds.
        return linearize(app->arguments().front(), variables, dimensions);
      }
      const auto &ops = term->context().Int.operators;
      if(op != ops.add.get() && op != ops.sub.get() && op != ops.neg.get() && op != ops.mul.get()) {
        return {};
      }

      const auto &args = app->arguments();
      auto form = linearize(args.front(), variables, dimensions);
      if(form.empty()) {
        return {};
      }
      if(op == ops.neg.get() || (op == ops.sub.get() && args.size() == 1)) {
        for(auto &coefficient: form) {
          coefficient = -coefficient;
        }
      }
      for(std::size_t i = 1; i < args.size(); ++i) {
        auto other = linearize(args[i], variables, dimensions);
        if(other.empty()) {
          return {};
        }
        if(op == ops.mul.get()) {
          if(!is_scalar(other)) {
            if(!is_scalar(form)) {
              return {};
            }
            form.swap(other);
          }
          for(auto &coefficient: form) {
            coefficient *= other.back();
          }
        } else {
          for(std::size_t j = 0; j < form.size(); ++j) {
            if(op == ops.add.get()) {
              form[j] += other[j];
            } else {
              form[j] -= other[j];
            }
          }
        }
      }
      return form;
    }

    void add_guard(numeric::Rule &rule, const Variables &variables, const tf::Expr &guard, bool negated = false) {
      auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(guard);
      if(!app) {
        return;
      }
      const auto &boolean = guard->context().Bool.operators;
      const auto &integer = guard->context().Int.operators;
      const auto &args = app->arguments();
      auto op = app->$operator();
      if(op == boolean.Not.get()) {
        add_guard(rule, variables, args.front(), !negated);
        return;
      }
      if((!negated && op == boolean.And.get()) || (negated && op == boolean.Or.get())) {
        for(const auto &arg: args) {
          add_guard(rule, variables, arg, negated);
        }
        return;
      }
      if(args.size() != 2) {
        return;
      }

      auto relation = numeric::Relation::equal;
      bool reverse = false;
      if(op == integer.lt.get() || op == integer.le.get() || op == integer.gt.get() || op == integer.ge.get()) {
        bool strict = op == integer.lt.get() || op == integer.gt.get();
        relation = strict != negated ? numeric::Relation::greater : numeric::Relation::greater_equal;
        reverse = (op == integer.lt.get() || op == integer.le.get()) != negated;
      } else if(op != boolean.eq.get() || negated) {
        // Distinct arrays can have equal lengths. Only a positive array
        // equality implies equality of the corresponding dimensions.
        return;
      }

      auto left = linearize(args[reverse ? 1 : 0], variables, rule.dimensions);
      auto right = linearize(args[reverse ? 0 : 1], variables, rule.dimensions);
      if(left.empty() || right.empty()) {
        return;
      }
      for(std::size_t i = 0; i < left.size(); ++i) {
        left[i] -= right[i];
      }
      rule.guard.push_back({std::move(left), relation});
    }

    numeric::Rule encode_rule(const Problem &problem, const Predicates &predicates, const CHCClause &clause) {
      numeric::Rule rule;
      std::vector<tf::Expr> actuals;
      std::unordered_set<tf::Expr> ignored;
      auto encode_atom = [&](const tf::Expr &atom) {
        const auto &predicate = problem.predicate_of(atom);
        const auto &args = arguments_of(atom);
        numeric::Application application{predicates.at(&predicate), actuals.size()};
        for(std::size_t i = 0; i < args.size(); ++i) {
          if(predicate.length(i)) {
            actuals.push_back(problem.context().SizedArray.size(args[i]));
          } else if(tracked_integer(predicate, i)) {
            actuals.push_back(args[i]);
          } else if(args[i]->sort()->is_int() && args[i]->is_constant()) {
            // A compound data argument may still contain useful scalar temporaries.
            ignored.insert(args[i]);
          }
        }
        return application;
      };
      for(const auto &atom: clause.body) {
        rule.body.push_back(encode_atom(atom));
      }
      rule.head = encode_atom(clause.head);

      // A scalar can occur at both tracked and untracked positions.
      std::unordered_set<tf::Expr> used;
      for(const auto &actual: actuals) {
        for(const auto &variable: problem.context().free_variables(actual)) {
          ignored.erase(variable);
          used.insert(variable);
        }
      }
      for(const auto &variable: problem.context().free_variables(clause.guard)) {
        used.insert(variable);
      }

      Variables variables;
      for(const auto &variable: clause.variables) {
        if((variable->sort()->is_int() || variable->sort()->is_sized_array()) &&
           used.contains(variable) && !ignored.contains(variable)) {
          variables.emplace(variable, actuals.size() + variables.size());
        }
      }

      // Each argument occurrence has a separate local dimension, even for P(x, x).
      rule.dimensions = actuals.size() + variables.size();
      add_guard(rule, variables, clause.guard);
      for(std::size_t i = 0; i < actuals.size(); ++i) {
        auto form = linearize(actuals[i], variables, rule.dimensions);
        if(!form.empty()) {
          for(auto &coefficient: form) {
            coefficient = -coefficient;
          }
          form[i] = 1;
          rule.guard.push_back({std::move(form), numeric::Relation::equal});
        }
      }
      return rule;
    }

    tf::Expr decode_invariant(tf::Context &context, const std::vector<tf::Expr> &parameters,
                              const numeric::Invariant &invariant) {
      if(invariant.bottom) {
        return context.Bool.False();
      }
      if(invariant.constraints.empty()) {
        return context.Bool.True();
      }
      auto zero = context.Int.value("0")->expr();
      std::vector<tf::Expr> conjuncts;
      for(const auto &[form, relation]: invariant.constraints) {
        std::vector<tf::Expr> terms;
        for(std::size_t i = 0; i < parameters.size(); ++i) {
          if(form[i] != 0) {
            auto coefficient = context.Int.value(form[i].get_str())->expr();
            terms.push_back(context.mul(coefficient, parameters[i]));
          }
        }
        terms.push_back(context.Int.value(form.back().get_str())->expr());
        auto sum = terms.size() == 1 ? terms.front() : context.add(std::move(terms));
        if(relation == numeric::Relation::equal) {
          conjuncts.push_back(context.eq(sum, zero));
        } else if(relation == numeric::Relation::greater_equal) {
          conjuncts.push_back(context.le(zero, sum));
        } else {
          conjuncts.push_back(context.lt(zero, sum));
        }
      }
      return conjuncts.size() == 1 ? conjuncts.front() : context.And(std::move(conjuncts));
    }

  }

  //*-- AbstractInterpreter
  AbstractInterpreter::AbstractInterpreter(AbsIntDomain domain)
      : _domain(domain) {}

  void AbstractInterpreter::run(Problem &problem) const {
    Predicates predicates;
    std::vector<std::vector<tf::Expr>> parameters;
    numeric::Program program;
    program.iterations = 2 * problem.assertions().size();
    for(const auto &predicate: problem.predicates()) {
      predicates.emplace(&predicate, parameters.size());
      auto &tracked = parameters.emplace_back();
      for(std::size_t i = 0; i < predicate.parameters().size(); ++i) {
        if(predicate.length(i)) {
          tracked.push_back(predicate.length(i));
        } else if(tracked_integer(predicate, i)) {
          tracked.push_back(predicate.parameters()[i]);
        }
      }
      program.arities.push_back(tracked.size());
    }

    for(const auto &assertion: problem.assertions()) {
      const auto &clause = assertion.chc();
      if(!clause) {
        throw std::invalid_argument("Abstract interpretation requires CHCs");
      }
      if(!clause->is_query()) {
        program.rules.push_back(encode_rule(problem, predicates, *clause));
      }
    }

    Preanalysis result;
    auto invariants = numeric::analyze(program, _domain, result.converged);
    for(std::size_t i = 0; i < invariants.size(); ++i) {
      const auto &predicate = problem.predicates()[i];
      auto invariant = decode_invariant(problem.context(), parameters[i], invariants[i]);
#ifndef NDEBUG
      std::cout << "ai " << predicate.name() << ": " << problem.context().to_string(invariant) << "\n";
#endif
      result.invariants.emplace(predicate.symbol(), std::move(invariant));
    }
    problem.set_preanalysis(std::move(result));
  }

}
