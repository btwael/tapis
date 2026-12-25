//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/aggregation/query.hh"

#include <algorithm>
#include <unordered_map>
#include <utility>
#include "definitions.hh"
#include "lemmas.hh"
#include "../variables.hh"

namespace tapis::aggregation {

  namespace tf = termface::core;

  namespace {

    // At the outer existential level of a violation a fresh constant is
    // a witness. Never move a choice through a universal dependency.
    tf::Expr open_witnesses(const tf::Expr &expression, bool positive) {
      auto &context = expression->context();
      if(auto binder = std::dynamic_pointer_cast<tf::QuantifiedExpr>(expression)) {
        if(positive != (binder->quantifier() == tf::Quantifier::exists)) { return expression; }
        std::unordered_map<tf::Expr, tf::Expr> substitution;
        for(const auto &variable: binder->variables()) {
          substitution.emplace(variable, context.fresh_constant("!witness", variable->sort()));
        }
        auto body = context.substitute_free_constants(binder->formula(), std::move(substitution));
        return open_witnesses(body, positive);
      }
      auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(expression);
      if(!app) { return expression; }
      const auto &ops = context.Bool.operators;
      auto op = app->$operator();
      if(op != ops.And.get() && op != ops.Or.get() && op != ops.Not.get() && op != ops.implies.get()) {
        return expression;
      }
      auto args = app->arguments();
      for(std::size_t i = 0; i < args.size(); ++i) {
        bool flip = op == ops.Not.get() || (op == ops.implies.get() && i == 0);
        args[i] = open_witnesses(args[i], positive != flip);
      }
      return args == app->arguments() ? expression : context.apply(*op, std::move(args));
    }

  } // namespace

  //*-- Query
  Query::Query(const tf::Expr &formula) : _formula(formula) {
    observe(formula);
    if(std::ranges::any_of(_uses, [](const Use &use) { return !use.variables.empty(); })) {
      _formula = open_witnesses(formula, true);
      if(_formula != formula) {
        _uses.clear();
        observe(_formula);
      }
    }
  }

  void Query::observe(const tf::Expr &expression) {
    auto previous = _uses.size();
    std::vector<tf::Expr> bound;
    auto visit = [&](auto &self, const tf::Expr &term) -> void {
      if(term->is_quantified()) {
        auto binder = std::static_pointer_cast<tf::QuantifiedExpr>(term);
        auto depth = bound.size();
        bound.insert(bound.end(), binder->variables().begin(), binder->variables().end());
        self(self, binder->formula());
        bound.resize(depth);
        return;
      }
      if(!term->is_application()) { return; }
      auto app = std::static_pointer_cast<tf::AppExpr>(term);
      for(const auto &argument: app->arguments()) { self(self, argument); }
      if(!app->is_uf_app()) { return; }
      auto aggregate = Term::match(term);
      if(!aggregate) { return; }
      Use use{*aggregate, {}};
      if(!bound.empty()) {
        auto free = symbols::free_variables(term);
        for(const auto &variable: bound) {
          if(free.erase(variable)) { use.variables.push_back(variable); }
        }
      }
      _uses.push_back(std::move(use));
    };
    visit(visit, expression);
    if(expression != _formula && _uses.size() != previous) { _aggregate_arguments = true; }
  }

  tf::Expr Query::Use::close(tf::Expr formula) const {
    // Even for a call underneath an existential, the definition must hold
    // for every possible valuation of its arguments.
    if(variables.empty()) { return formula; }
    return formula->context().forall(variables, std::move(formula));
  }

  tf::CheckResult Query::check(tf::Solver &solver, unsigned long *queries, std::vector<tf::Expr> preferences) const {
    using Result = tf::CheckResult;
    using Terms = std::vector<tf::Expr>;
    auto &context = solver.context();
    auto probe = [&](Terms assumptions) {
      if(queries) { ++*queries; }
      return solver.check(std::move(assumptions));
    };
    if(empty()) { return probe({_formula}); }

    Definitions definitions(context);
    bool quantified = std::ranges::any_of(_uses, [](const Use &use) { return !use.variables.empty(); });
    if(quantified && !_aggregate_arguments) {
      // Restrict the witness arrays instead of bounding a universally
      // quantified endpoint. These examples remain exact for every integer.
      for(unsigned width: {0u, 1u, 3u}) {
        auto candidate = definitions.sparse(_formula, width);
        if(!candidate) { break; }
        if(probe({candidate}) == Result::sat) { return Result::sat; }
      }
    }
    solver.add(_formula);
    // Sharing a value between a symbolic count target and the observed
    // cells makes matching examples available early in the search.
    bool symbolic_count = std::ranges::any_of(_uses, [](const Use &use) {
      auto target = use.term.counted_value();
      return target && !target->is_literal();
    });
    if(!quantified && symbolic_count && !preferences.empty()) {
      for(const auto &use: _uses) { preferences.push_back(use.close(definitions.expand(use.term, 2))); }
      if(probe(std::move(preferences)) == Result::sat) { return Result::sat; }
    }
    Lemmas lemmas(definitions, _formula);
    Terms relaxed;
    for(const auto &use: _uses) {
      const auto &term = use.term;
      auto value = definitions.range(term, term.array());
      relaxed.push_back(use.close(context.eq(term.expression(), value)));
      relaxed.push_back(use.close(lemmas.instantiate(term)));
    }
    // A relaxation proves validity, but its model may assign arbitrary
    // values to unobserved prefixes. Never extract a counterexample from it.
    if(probe(relaxed) == Result::unsat) { return Result::unsat; }

    // Restrict interval widths, never the array or its indices. A model
    // of an exact expansion is a genuine counterexample at any offset.
    for(unsigned width: {1u, 3u, 8u}) {
      if(quantified) { break; }
      Terms finite;
      for(const auto &use: _uses) { finite.push_back(use.close(definitions.expand(use.term, width))); }
      if(probe(std::move(finite)) == Result::sat) { return Result::sat; }
    }

    for(const auto &use: _uses) { relaxed.push_back(use.close(definitions.recurrence(use.term))); }
    return probe(std::move(relaxed));
  }

} // namespace tapis::aggregation
