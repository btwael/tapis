//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/problem.hh"
#include "termface/core/solver.hh"

namespace tapis::analysis::absint {

  /// Check closure under all facts and rules. Missing predicates denote true.
  bool is_inductive(const Problem &problem, const Solution &invariants, termface::core::Solver &solver);

  /// Keep jointly inductive conjuncts, preserving the already certified facts in known.
  /// The result contains one interpretation for every predicate, including true.
  Solution filter_candidates(const Problem &problem, const Solution &proposed, const Solution &known,
                             termface::core::Solver &solver);

} // namespace tapis::analysis::absint
