//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/engines/attributes/enumerator.hh"

namespace tapis::HornICE::qdt {

  //*-- BooleanEnumerator
  class BooleanEnumerator: public FiniteEnumerator {
  public:
    using FiniteEnumerator::FiniteEnumerator;

  private:
    void generate() override {
      for(const auto &symbol: terms()) { emit(symbol); }
    }
  };

} // namespace tapis::HornICE::qdt
