//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "bound.hh"

namespace tapis::HornICE::qdt {

  //*-- DifferenceBoundEnumerator
  class DifferenceBoundEnumerator: public BoundEnumerator {
  public:
    using BoundEnumerator::BoundEnumerator;

  private:
    Terms build_bases() const override;
  };

} // namespace tapis::HornICE::qdt
