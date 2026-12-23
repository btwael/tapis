//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <cstddef>
#include <vector>
#include "tapis/problem.hh"

namespace tapis::analysis {

  //*-- StableParameterMapping
  struct StableParameterMapping {
    termface::core::Expr symbol;
    std::vector<std::size_t> positions; // Original positions, in the shared tuple's order.
  };

  //*-- StableParameterGroup
  struct StableParameterGroup {
    std::vector<StableParameterMapping> predicates;
    // Assertion indices whose head tuple is inherited from one body occurrence.
    std::vector<std::size_t> preserved_clauses;
  };

  //*-- StableParameters
  /// Each predicate participates in at most one shared factor.
  using StableParameters = std::vector<StableParameterGroup>;

  /// Discover tuples carried unchanged between related predicates.
  StableParameters stable_parameters(const Problem &problem);

} // namespace tapis::analysis
