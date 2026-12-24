//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/engines/hornice/qdt/quantifier.hh"
#include "enumerator.hh"

namespace tapis::HornICE::qdt {

  //*-- AttributeSynthesizer
  /// Generate tests for one fixed set of learning views.
  class AttributeSynthesizer {
  public:
    AttributeSynthesizer(QuantifierManager &manager, const LearningViews &views);

    //*- properties

    inline const Attributes &attributes() const { return _manager.attributes(); }

    inline unsigned long initial_value_bound() const { return _initial_value_bound; }

    //*- methods

    /// Split a tied group using only the domains configured for its predicate.
    bool refine(const UnresolvedGroups &groups);

  private:
    AttributeManager _manager;
    std::map<const Predicate *, EnumerationTerms::Enumerators> _enumerators;
    unsigned long _initial_value_bound;
  };

} // namespace tapis::HornICE::qdt
