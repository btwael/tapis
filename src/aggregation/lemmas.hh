//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <unordered_map>
#include <vector>
#include "definitions.hh"

namespace tapis::aggregation {

  //*-- Lemmas
  /// Instances at observed endpoints and consequences of equality on a segment.
  class Lemmas {
  public:
    Lemmas(Definitions &definitions, const termface::core::Expr &formula);

    //*- methods

    termface::core::Expr instantiate(const Term &term) const;

  private:
    using Expr = termface::core::Expr;
    using Terms = std::vector<Expr>;

    Definitions &_definitions;
    std::unordered_map<Expr, Terms> _comparisons;

    //*- methods

    void collect(const Expr &expression, Terms &bound);
  };

} // namespace tapis::aggregation
