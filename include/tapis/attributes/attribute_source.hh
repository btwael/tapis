//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "attribute.hh"

namespace tapis::attributes {

  //*-- AttributeSource
  /// Supply the ordered tests for each predicate, including predicates
  /// with no tests. A fixed source requires no refinement.
  class AttributeSource {
  public:
    virtual ~AttributeSource() = default;

    //*- properties

    virtual const Attributes &attributes() const = 0;

    virtual const Preferences &preferences() const {
      static const Preferences empty;
      return empty;
    }

    //*- methods

    /// Return true only if a new test separates a previously tied group.
    virtual bool refine(const UnresolvedGroups &) { return false; }
  };

} // namespace tapis::attributes
