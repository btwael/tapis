//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/engines/attributes/enumerator.hh"

namespace tapis::HornICE::qdt {

  /// Use an observed value as the cut when the next integer bound is insufficient.
  tf::Expr separating_bound(const Enumerator::Terms &bases, const Datapoints &group);

  //*-- BoundEnumerator
  /// Build the domain's left sides once, then enumerate their bounds in
  /// increasing magnitude, with the negative bound first for each base.
  class BoundEnumerator: public Enumerator {
  public:
    using Enumerator::Enumerator;

    //*- methods

    tf::Expr separator(const Datapoints &group) const final;

    void enumerate() final;

  private:
    long _bound = 0;
    Terms _bases;

    //*- methods

    virtual Terms build_bases() const = 0;
  };

} // namespace tapis::HornICE::qdt
