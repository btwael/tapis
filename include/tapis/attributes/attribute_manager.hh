//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "attribute_source.hh"

namespace tapis::attributes {

  //*-- AttributeManager
  /// Own each test once and preserve its enumeration order for breaking ties.
  class AttributeManager: public AttributeSource {
  public:
    AttributeManager() = default;

    explicit AttributeManager(const LearningViews &views);

    AttributeManager(const AttributeManager &) = delete;

    AttributeManager &operator=(const AttributeManager &) = delete;

    //*- properties

    const Attributes &attributes() const override { return _attributes; }

    //*- methods

    /// Drop attributes and all cached evaluations before replacing the sample.
    void reset(const LearningViews &views);

    const Attribute *get_attribute(const Predicate *predicate, const tf::Expr &constraint);

  private:
    struct ConstraintLess {
      bool operator()(const tf::Expr &left, const tf::Expr &right) const;
    };

    std::map<const Predicate *, std::map<tf::Expr, Attribute, ConstraintLess>> _cache;
    Attributes _attributes;
  };

} // namespace tapis::attributes
