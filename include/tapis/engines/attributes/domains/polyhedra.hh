//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/engines/attributes/enumerator.hh"

namespace tapis::HornICE::qdt {

  //*-- PolyhedraEnumerator
  class PolyhedraEnumerator: public Enumerator {
  public:
    using Enumerator::Enumerator;

    //*- methods

    tf::Expr separator(const Datapoints &group) const override;

    void enumerate() override;

  private:
    long _bound = 0;
  };

} // namespace tapis::HornICE::qdt
