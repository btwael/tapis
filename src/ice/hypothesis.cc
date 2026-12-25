//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/ice/hypothesis.hh"

#include <string>
#include <utility>
#include <vector>

namespace tapis::ice {

  namespace tf = termface::core;

  namespace {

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
      std::size_t count = 1;
      for(std::size_t i = 0; i < variables.size(); ++i) {
        if(max_size > budget / count) { return body; }
        count *= max_size;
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
        for(unsigned long i = 0; i < max_size; ++i) {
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
    // QDT guards every quantified index by 0 <= k < length. Only the bounded
    // search enforces length <= max_size, so only it may expand the quantifiers.
    if(!_guarded_indices || max_size == 0) { return _body; }
    constexpr std::size_t max_instances = 256;
    return expand_guarded(_body, max_size, expand, max_instances);
  }

} // namespace tapis::ice
