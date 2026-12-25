//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/aggregation/term.hh"
#include "termface/core/context.hh"

namespace tapis::aggregation {

  //*-- Definitions
  /// A signed prefix P has P(0) = 0 and P(i + 1) - P(i) = contribution(i).
  /// Only differences over nonempty intervals denote a sum or a count.
  class Definitions {
  public:
    explicit Definitions(termface::core::Context &context);

    //*- methods

    termface::core::Expr range(const Term &term, const termface::core::Expr &array);

    termface::core::Expr step(const Term &term, const termface::core::Expr &index);

    termface::core::Expr recurrence(const Term &term);

    termface::core::Expr expand(const Term &term, unsigned width) const;

    termface::core::Expr sparse(const termface::core::Expr &formula, unsigned width);

  private:
    using Expr = termface::core::Expr;

    termface::core::Context &_context;
    Expr _zero, _one;
    Expr _sum, _count;

    //*- methods

    Expr prefix(const Expr &array, const Expr &end, const Expr &target);

    Expr contribution(const Expr &value, const Expr &target) const;
  };

} // namespace tapis::aggregation
