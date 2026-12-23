//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/problem.hh"

namespace tapis {

  enum class Validation { valid, invalid, unknown };

  /// Negate a clause after substituting interpretations for its predicate atoms.
  termface::core::Expr violation(const CHCClause &clause, const termface::core::Expr &lhs,
                                 const termface::core::Expr &rhs);

  /// Restrict the check to queries only when the rules are already certified.
  Validation validate_solution(const Problem &problem, const Solution &solution, unsigned timeout_ms,
                               bool queries_only = false);

} // namespace tapis
