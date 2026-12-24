//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/learning_view.hh"

namespace tapis::diagramization {

  //*-- Problem
  /// A stage may change the learning predicates without rewriting the CHCs.
  /// The original problem and the passes own the declarations.
  class Problem {
  public:
    explicit Problem(const tapis::Problem &problem);

    //*- properties

    inline LearningViews &views() { return _views; }

    inline const LearningViews &views() const { return _views; }

    //*- methods

    void replace(const Predicate *predicate, const Predicate *left, const Predicate *right);

  private:
    LearningViews _views;
  };

} // namespace tapis::diagramization
