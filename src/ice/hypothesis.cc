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

    tf::Expr expand_guarded(const tf::Expr &body, unsigned long max_size, std::optional<tf::Quantifier> expand) {
      auto &context = body->context();
      // Both composition operators preserve polarity. Stop at a binder so that
      // expansion never crosses a quantifier into a different scope.
      if(auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(body)) {
        bool conjunction = app->$operator() == context.Bool.operators.And.get();
        if(!conjunction && app->$operator() != context.Bool.operators.Or.get()) { return body; }
        std::vector<tf::Expr> terms;
        bool changed = false;
        for(const auto &arg: app->arguments()) {
          changed |= terms.emplace_back(expand_guarded(arg, max_size, expand)) != arg;
        }
        if(!changed) { return body; }
        return conjunction ? context.And(std::move(terms)) : context.Or(std::move(terms));
      }

      auto quantified = std::dynamic_pointer_cast<tf::QuantifiedExpr>(body);
      if(!quantified || (expand && quantified->quantifier() != *expand)) { return body; }

      // Keep the quantified form if the Cartesian product would be too large.
      const auto &variables = quantified->variables();
      constexpr std::size_t max_instances = 256;
      std::size_t count = 1;
      for(std::size_t i = 0; i < variables.size(); ++i) {
        if(max_size > max_instances / count) { return body; }
        count *= max_size;
      }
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
      if(instances.size() == 1) { return instances.front(); }
      return quantified->quantifier() == tf::Quantifier::forall ? context.And(std::move(instances))
                                                                : context.Or(std::move(instances));
    }

  } // namespace

  //*-- LambdaDefinition
  LambdaDefinition::LambdaDefinition(const Predicate *predicate, tf::Expr body, bool guarded_indices)
      : _predicate(predicate), _body(std::move(body)), _guarded_indices(guarded_indices) {}

  tf::Expr LambdaDefinition::bounded_body(unsigned long max_size, std::optional<tf::Quantifier> expand) const {
    // QDT guards every quantified index by 0 <= k < length. Only the bounded
    // search enforces length <= max_size, so only it may expand the quantifiers.
    if(!_guarded_indices || max_size == 0) { return _body; }
    return expand_guarded(_body, max_size, expand);
  }

} // namespace tapis::ice
