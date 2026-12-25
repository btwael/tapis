//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "termface/core/solver.hh"

namespace tapis::aggregation {

  /// Expand sums and counts exactly for arrays of length at most max_size.
  /// The result includes the length constraints for the expanded arrays.
  termface::core::Expr bounded(const termface::core::Expr &formula, unsigned long max_size);

  /// Check an unbounded violation. Only an unsatisfiable relaxation is conclusive.
  termface::core::CheckResult check(termface::core::Solver &solver, const termface::core::Expr &formula,
                                    unsigned long *queries = nullptr);

} // namespace tapis::aggregation
