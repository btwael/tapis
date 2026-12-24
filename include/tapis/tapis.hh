//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/result.hh"

namespace tapis {

  //*-- Tapis
  /// Verify the supplied Horn clauses. The caller owns the problem and
  /// lifts a solution through any preprocessing applied before verification.
  class Tapis {
  public:
    explicit Tapis(const Problem &problem) : _problem(problem) {}

    //*- methods

    VerificationResult verify() const;

  private:
    const Problem &_problem;
  };

} // namespace tapis
