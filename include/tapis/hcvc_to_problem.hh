//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/problem.hh"

namespace hcvc {
  class ClauseSet;
}

namespace tapis {

  /// Translate a sliced clause set. No HCVC objects are retained by the problem.
  Problem to_problem(const hcvc::ClauseSet &clauses, termface::core::Context &context);

}
