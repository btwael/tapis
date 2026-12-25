//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <utility>
#include <vector>
#include "tapis/aggregation/term.hh"
#include "termface/core/context.hh"

namespace tapis::aggregation {

  namespace tf = termface::core;

  //*-- Rewriter
  /// Keep aggregate operands inside their original quantifier scopes.
  template<typename Replace>
  tf::Expr rewrite(const tf::Expr &formula, Replace replace, bool native = false) {
    auto &context = formula->context();
    std::vector<tf::Expr> bound;
    auto visit = [&](auto &self, const tf::Expr &expression) -> tf::Expr {
      if(auto quantified = std::dynamic_pointer_cast<tf::QuantifiedExpr>(expression)) {
        auto depth = bound.size();
        const auto &variables = quantified->variables();
        bound.insert(bound.end(), variables.begin(), variables.end());
        auto body = self(self, quantified->formula());
        bound.resize(depth);
        if(body == quantified->formula()) { return expression; }
        return quantified->quantifier() == tf::Quantifier::forall ? context.forall(variables, body)
                                                                  : context.exists(variables, body);
      }
      auto application = std::dynamic_pointer_cast<tf::AppExpr>(expression);
      if(!application) { return expression; }
      const auto &args = application->arguments();
      std::vector<tf::Expr> updated;
      for(std::size_t i = 0; i < args.size(); ++i) {
        auto next = self(self, args[i]);
        if(next != args[i]) {
          if(updated.empty()) { updated = args; }
          updated[i] = std::move(next);
        }
      }
      auto result = expression;
      if(!updated.empty()) {
        if(auto op = std::dynamic_pointer_cast<tf::OpAppExpr>(expression)) {
          result = context.apply(*op->$operator(), std::move(updated));
        } else {
          result = context.apply(std::static_pointer_cast<tf::UFAppExpr>(expression)->uf(), std::move(updated));
        }
      }
      if(auto term = Term::match(result); term && term->native() == native) { return replace(*term, result, bound); }
      return result;
    };
    return visit(visit, formula);
  }

} // namespace tapis::aggregation
