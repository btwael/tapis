//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <set>
#include <string>
#include <string_view>
#include <vector>
#include "termface/core/expr.hh"

namespace tapis {

  //*-- QuantifierSpec
  struct QuantifierSpec {
    termface::core::Quantifier kind;
    /// An empty selection ranges over all observed arrays of the predicate.
    std::set<std::string> arrays;
  };

  //*-- QuantificationPlan
  struct QuantificationPlan {
    using Prefix = std::vector<QuantifierSpec>;
    enum class Connective { none, conjunction, disjunction };

    Prefix left{{termface::core::Quantifier::forall, {}}};
    Prefix right;
    Connective connective = Connective::none;

    //*- methods

    static QuantificationPlan parse(std::string_view text);
  };

} // namespace tapis
