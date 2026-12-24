//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <map>
#include <optional>
#include <unordered_map>
#include <vector>
#include "tapis/problem.hh"
#include "tapis/engines/buckets.hh"
#include "tapis/engines/hornice/datapoint.hh"

namespace tapis::HornICE::qdt {

  namespace tf = termface::core;

  /// Rewrite a candidate over the current dimensions. Clause-local symbols
  /// without a representative cannot be evaluated on a diagram.
  std::optional<tf::Expr> project_term(const LearningView &view, const tf::Expr &term);

  /// Evaluate a scalar term on a projected sample.
  tf::Value evaluate_term(const tf::Expr &term, const Datapoint *diagram);

  //*-- Attribute
  class Attribute {
  public:
    Attribute(const Predicate *predicate, tf::Expr constraint);

    //*- properties

    inline tf::Expr constraint() const { return _constraint; }

    inline const Predicate *predicate() const { return _predicate; }

    //*- methods

    bool satisfied_by(const Datapoint *diagram) const;

    bool separates(const Datapoints &group) const;

  private:
    const Predicate *_predicate;
    tf::Expr _constraint;

    mutable std::unordered_map<const Datapoint *, bool> _sat_cache;
  };

  using Attributes = std::map<const Predicate *, std::vector<const Attribute *>>;
  using UnresolvedGroups = std::map<const Predicate *, std::vector<Datapoints>>;

  //*-- AttributeManager
  /// Own each test once and preserve its enumeration order for breaking ties.
  class AttributeManager {
  public:
    AttributeManager() = default;

    explicit AttributeManager(const LearningViews &views);

    AttributeManager(const AttributeManager &) = delete;

    AttributeManager &operator=(const AttributeManager &) = delete;

    //*- properties

    inline const Attributes &attributes() const { return _attributes; }

    //*- methods

    const Attribute *get_attribute(const Predicate *predicate, const tf::Expr &constraint);

  private:
    struct ConstraintLess {
      bool operator()(const tf::Expr &left, const tf::Expr &right) const;
    };

    std::map<const Predicate *, std::map<tf::Expr, Attribute, ConstraintLess>> _cache;
    Attributes _attributes;
  };

} // namespace tapis::HornICE::qdt
