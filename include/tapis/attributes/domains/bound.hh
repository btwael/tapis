//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/attributes/enumerator.hh"

namespace tapis::attributes {

  /// Use an observed value as the cut when the next integer bound is insufficient.
  tf::Expr separating_bound(const Enumerator::Terms &bases, const ice::Datapoints &group);

  //*-- BoundEnumerator
  /// Build the domain's left sides once, then enumerate their bounds in
  /// increasing magnitude, with the negative bound first for each base.
  class BoundEnumerator: public Enumerator {
  public:
    using Enumerator::Enumerator;

    //*- methods

    tf::Expr separator(const ice::Datapoints &group) const final;

    void enumerate() final;

  private:
    long _bound = 0;
    Terms _bases;

    //*- methods

    virtual Terms build_bases() const = 0;
  };

} // namespace tapis::attributes
