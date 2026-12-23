//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <cstddef>
#include <vector>
#include "termface/core/expr.hh"

namespace tapis::analysis {

  //*-- parameter_equalities()
  /// Map each position to the first parameter in its proven integer equality class.
  std::vector<std::size_t> parameter_equalities(const std::vector<termface::core::Expr> &parameters,
                                                const termface::core::Expr &invariant);

} // namespace tapis::analysis
