//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/diagramization/quantification.hh"

namespace tapis::diagramization {

  //*-- Universal
  class Universal final: public Quantification {
  public:
    explicit Universal(QuantifierManager &manager, bool quantify = true)
        : Quantification(manager, termface::core::Quantifier::forall, quantify) {}
  };

} // namespace tapis::diagramization
