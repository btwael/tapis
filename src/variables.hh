//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <algorithm>
#include <stdexcept>
#include <unordered_set>
#include "tapis/aggregation/term.hh"
#include "tapis/problem.hh"

namespace tapis::symbols {

  namespace tf = termface::core;
  using Variables = std::unordered_set<tf::Expr>;

  // Termface's syntactic free-variable collector compares names and sorts.
  // Here an inner binder hides only occurrences of its own declaration.
  inline void collect(const tf::Expr &expression, std::vector<tf::Expr> &bound, Variables &free, Variables &visited) {
    if(!visited.insert(expression).second) return;
    if(expression->is_constant()) {
      if(std::ranges::find(bound, expression) == bound.end()) free.insert(expression);
    } else if(auto app = std::dynamic_pointer_cast<tf::AppExpr>(expression)) {
      if(auto uf = std::dynamic_pointer_cast<tf::UFAppExpr>(expression); uf && !aggregation::Term::match(expression)) {
        collect(uf->uf(), bound, free, visited);
      }
      for(const auto &argument: app->arguments()) collect(argument, bound, free, visited);
    } else if(auto quantified = std::dynamic_pointer_cast<tf::QuantifiedExpr>(expression)) {
      auto scope = bound.size();
      bound.insert(bound.end(), quantified->variables().begin(), quantified->variables().end());
      Variables nested;
      collect(quantified->formula(), bound, free, nested);
      bound.resize(scope);
    }
  }

  inline Variables free_variables(const tf::Expr &expression) {
    std::vector<tf::Expr> bound;
    Variables result, visited;
    collect(expression, bound, result, visited);
    return result;
  }

} // namespace tapis::symbols
