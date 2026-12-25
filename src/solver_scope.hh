//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "termface/core/solver.hh"

namespace tapis {

  //*-- SolverScope
  class SolverScope {
  public:
    explicit SolverScope(termface::core::Solver &solver) : _solver(solver) { _solver.push(); }

    SolverScope(const SolverScope &) = delete;

    SolverScope &operator=(const SolverScope &) = delete;

    ~SolverScope() { _solver.pop(); }

  private:
    termface::core::Solver &_solver;
  };

} // namespace tapis
