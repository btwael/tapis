//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/problem.hh"

namespace tapis {

  //*-- Engine
  class Engine {
  public:
    explicit Engine(const Problem &problem);

    virtual ~Engine();

    //*- properties

    inline const Problem &problem() const {
      return _problem;
    }

    //*- methods

    virtual void solve() = 0;

  private:
    const Problem &_problem;
  };

}
