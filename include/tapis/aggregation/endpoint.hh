//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <utility>
#include <vector>
#include "termface/core/expr.hh"

namespace tapis::aggregation {

  /// Each pair gives an endpoint and an optional length. Eliminate
  /// definitions and bind the rest over [0, length] or all integers.
  termface::core::Expr
  bind_endpoints(const std::vector<std::pair<termface::core::Expr, termface::core::Expr>> &endpoints,
                 termface::core::Expr body);

} // namespace tapis::aggregation
