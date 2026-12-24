//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <vector>
#include "termface/core/context.hh"

namespace tapis::HornICE::qdt {

  namespace tf = termface::core;

  //*-- TermPattern
  /// Each occurrence gets its own placeholder, including repeated reads of the same array.
  struct TermPattern {
    std::vector<tf::Expr> indices;
    std::vector<tf::Expr> data;
    tf::Expr formula;

    //*- methods

    tf::Expr parameter(tf::Context &context, bool is_data) {
      auto variable = context.fresh_constant(is_data ? "!pd" : "!pi", context.Int.sort());
      (is_data ? data : indices).push_back(variable);
      return variable;
    }
  };

} // namespace tapis::HornICE::qdt
