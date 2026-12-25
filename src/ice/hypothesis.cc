//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/ice/hypothesis.hh"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace tapis::ice {

  namespace tf = termface::core;

  namespace {

    // Element witnesses have a strict upper guard. An aggregate endpoint
    // can also equal the length, even when the underlying array is empty.
    bool strict_index(const tf::Expr &formula, const tf::Expr &variable) {
      auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(formula);
      if(!app) { return false; }
      auto &context = formula->context();
      const auto &args = app->arguments();
      if(app->$operator() == context.Bool.operators.And.get()) {
        return std::any_of(args.begin(), args.end(), [&](const auto &arg) { return strict_index(arg, variable); });
      }
      if(app->$operator() != context.Int.operators.lt.get() || args.front() != variable) { return false; }
      auto upper = std::dynamic_pointer_cast<tf::OpAppExpr>(args[1]);
      // Only parameter arrays are subject to the search bound. A guard
      // against the length of a larger literal still permits q = max_size.
      return upper && upper->$operator() == context.SizedArray.operators.size.get() &&
             upper->arguments().front()->is_constant();
    }

    tf::Expr expand_guarded(const tf::Expr &body, unsigned long max_size, std::optional<tf::Quantifier> expand,
                            std::size_t budget) {
      auto &context = body->context();
      // Follow the positive positions of the lifted guards and compositions.
      if(auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(body)) {
        const auto &args = app->arguments();
        if(app->$operator() == context.Bool.operators.implies.get()) {
          auto consequent = expand_guarded(args[1], max_size, expand, budget);
          return consequent == args[1] ? body : context.implies(args[0], std::move(consequent));
        }
        bool conjunction = app->$operator() == context.Bool.operators.And.get();
        if(!conjunction && app->$operator() != context.Bool.operators.Or.get()) { return body; }
        std::vector<tf::Expr> terms;
        bool changed = false;
        for(const auto &arg: args) {
          changed |= terms.emplace_back(expand_guarded(arg, max_size, expand, budget)) != arg;
        }
        if(!changed) { return body; }
        return conjunction ? context.And(std::move(terms)) : context.Or(std::move(terms));
      }

      auto quantified = std::dynamic_pointer_cast<tf::QuantifiedExpr>(body);
      if(!quantified) { return body; }
      const auto &formula = quantified->formula();
      const auto &variables = quantified->variables();
      bool universal = quantified->quantifier() == tf::Quantifier::forall;
      if(expand && quantified->quantifier() != *expand) {
        // A retained binder still scopes every instance of the inner block.
        auto inner = expand_guarded(formula, max_size, expand, budget);
        if(inner == formula) { return body; }
        return universal ? context.forall(variables, std::move(inner)) : context.exists(variables, std::move(inner));
      }

      // Charge nested blocks against the Cartesian product of the whole prefix.
      if(max_size > budget) { return body; }
      auto width = max_size;
      if(!universal && !std::all_of(variables.begin(), variables.end(),
                                    [&](const auto &variable) { return strict_index(formula, variable); })) {
        ++width;
      }
      std::size_t count = 1;
      for(std::size_t i = 0; i < variables.size(); ++i) {
        if(width > budget / count) { return body; }
        count *= width;
      }
      auto inner = expand_guarded(formula, max_size, expand, budget / count);
      std::unordered_map<tf::Expr, tf::Expr> assignments;
      std::vector<tf::Expr> instances;
      instances.reserve(count);
      auto visit = [&](auto &self, std::size_t depth) -> void {
        if(depth == variables.size()) {
          instances.push_back(context.substitute_free_constants(inner, assignments));
          return;
        }
        for(unsigned long i = 0; i < width; ++i) {
          assignments[variables[depth]] = context.Int.value(std::to_string(i))->expr();
          self(self, depth + 1);
        }
      };
      visit(visit, 0);
      if(instances.size() == 1) { return instances.front(); }
      return universal ? context.And(std::move(instances)) : context.Or(std::move(instances));
    }

  } // namespace

  //*-- LambdaDefinition
  LambdaDefinition::LambdaDefinition(const Predicate *predicate, tf::Expr body, bool guarded_indices)
      : _predicate(predicate), _body(std::move(body)), _guarded_indices(guarded_indices) {}

  tf::Expr LambdaDefinition::bounded_body(unsigned long max_size, std::optional<tf::Quantifier> expand) const {
    // QDT guards indices by 0 <= k < length and endpoints by 0 <= q <= length.
    // Only the bounded search enforces length <= max_size.
    if(!_guarded_indices || max_size == 0) { return _body; }
    constexpr std::size_t max_instances = 256;
    return expand_guarded(_body, max_size, expand, max_instances);
  }

} // namespace tapis::ice
