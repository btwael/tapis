//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "bound.hh"

namespace tapis::HornICE::qdt {

  //*-- OctahedronEnumerator
  class OctahedronEnumerator: public BoundEnumerator {
  public:
    using BoundEnumerator::BoundEnumerator;

  private:
    Terms build_bases() const override;
  };

} // namespace tapis::HornICE::qdt
