//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <map>
#include <optional>
#include <unordered_map>
#include <vector>
#include "tapis/problem.hh"
#include "tapis/learning_view.hh"
#include "tapis/ice/datapoint.hh"

namespace tapis::attributes {

  namespace tf = termface::core;

  /// Rewrite a candidate over the current dimensions. Clause-local symbols
  /// without a representative cannot be evaluated on a projected datapoint.
  std::optional<tf::Expr> project_term(const LearningView &view, const tf::Expr &term);

  /// Evaluate a scalar term on a projected sample.
  tf::Value evaluate_term(const tf::Expr &term, const ice::Datapoint *point);

  //*-- Attribute
  class Attribute {
  public:
    Attribute(const Predicate *predicate, tf::Expr constraint);

    //*- properties

    inline tf::Expr constraint() const { return _constraint; }

    inline const Predicate *predicate() const { return _predicate; }

    //*- methods

    bool satisfied_by(const ice::Datapoint *point) const;

    bool separates(const ice::Datapoints &group) const;

    /// Evaluations are keyed by datapoint address and belong to one sample.
    inline void clear_evaluations() const { _sat_cache.clear(); }

  private:
    const Predicate *_predicate;
    tf::Expr _constraint;

    mutable std::unordered_map<const ice::Datapoint *, bool> _sat_cache;
  };

  using Attributes = std::map<const Predicate *, std::vector<const Attribute *>>;
  /// Within each group, try to require one test on every positive leaf.
  using Preferences = std::vector<std::vector<const Attribute *>>;
  using UnresolvedGroups = std::map<const Predicate *, std::vector<ice::Datapoints>>;

} // namespace tapis::attributes
