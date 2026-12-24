//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <unordered_map>
#include <variant>
#include "tapis/engines/attributes/attribute.hh"

namespace tapis::HornICE::qdt {

  using TreeFormulas = std::unordered_map<const Predicate *, tf::Expr>;

  struct InconsistentSample {};

  using TreeResult = std::variant<TreeFormulas, UnresolvedGroups, InconsistentSample>;

  //*-- DecisionTree
  /// Fit all predicates jointly using a fixed set of tests. Only the returned
  /// formulas or groups survive the solver scope of a learning attempt.
  class DecisionTree {
  public:
    //*- methods

    TreeResult learn(DatapointSet &sample, const Attributes &attributes) const;
  };

} // namespace tapis::HornICE::qdt
