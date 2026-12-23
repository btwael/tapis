//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <variant>
#include "tapis/problem.hh"

namespace tapis {

  //*-- VerificationResult
  struct Unsafe {};
  struct Unknown {};
  using VerificationResult = std::variant<Solution, Unsafe, Unknown>;

  //*-- Engine
  class Engine {
  public:
    explicit Engine(const Problem &problem);

    virtual ~Engine();

    //*- properties

    inline const Problem &problem() const { return _problem; }

    //*- methods

    virtual VerificationResult solve() = 0;

  private:
    const Problem &_problem;
  };

} // namespace tapis
