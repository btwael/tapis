//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/attributes/enumerator.hh"

namespace tapis::attributes {

  //*-- PolyhedraEnumerator
  class PolyhedraEnumerator: public Enumerator {
  public:
    using Enumerator::Enumerator;

    //*- methods

    tf::Expr separator(const ice::Datapoints &group) const override;

    void enumerate() override;

  private:
    long _bound = 0;
  };

} // namespace tapis::attributes
