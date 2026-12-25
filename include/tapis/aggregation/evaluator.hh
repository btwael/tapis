//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <memory>
#include <vector>
#include "termface/core/expr.hh"

namespace tapis::aggregation {

  //*-- Evaluator
  /// Aggregates over [lower, upper) of a fixed native array interpretation.
  /// Supplying a target counts occurrences instead of summing elements.
  class Evaluator {
  public:
    explicit Evaluator(termface::core::Value array);

    //*- methods

    termface::core::Value value(termface::core::Value lower, termface::core::Value upper,
                                termface::core::Value target = nullptr) const;

    /// Expand an observation into arithmetic over its symbolic arguments.
    /// No uninterpreted aggregate remains in the index discovery query.
    termface::core::Expr aggregate(termface::core::Expr lower, termface::core::Expr upper,
                                   termface::core::Expr target = nullptr) const;

  private:
    struct Segment {
      // A missing endpoint denotes an unbounded side of the segment.
      termface::core::Value lower, upper, element;
    };

    std::shared_ptr<termface::core::ArrayValue> _array;
    std::vector<Segment> _segments;
  };

} // namespace tapis::aggregation
