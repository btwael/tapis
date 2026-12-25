//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <unordered_map>
#include <variant>
#include "tapis/attributes/attribute.hh"

namespace tapis::dt {

  using TreeFormulas = std::unordered_map<const Predicate *, termface::core::Expr>;

  struct InconsistentSample {};

  using TreeResult = std::variant<TreeFormulas, attributes::UnresolvedGroups, InconsistentSample>;

  //*-- DecisionTree
  /// Fit all predicates jointly using a fixed set of tests. Only the returned
  /// formulas or groups survive the solver scope of a learning attempt.
  class DecisionTree {
  public:
    //*- methods

    TreeResult learn(ice::DatapointSet &sample, const attributes::Attributes &attributes,
                     const attributes::Preferences &preferences = {}) const;
  };

} // namespace tapis::dt
