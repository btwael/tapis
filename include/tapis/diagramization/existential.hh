//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/diagramization/quantification.hh"

namespace tapis::diagramization {

  //*-- Existential
  class Existential final: public Quantification {
  public:
    explicit Existential(QuantifierManager &manager, bool quantify = true)
        : Quantification(manager, termface::core::Quantifier::exists, quantify) {}
  };

} // namespace tapis::diagramization
