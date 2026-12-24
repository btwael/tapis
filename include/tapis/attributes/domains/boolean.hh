//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/attributes/enumerator.hh"

namespace tapis::attributes {

  //*-- BooleanEnumerator
  class BooleanEnumerator: public FiniteEnumerator {
  public:
    using FiniteEnumerator::FiniteEnumerator;

  private:
    void generate() override {
      for(const auto &symbol: terms()) { emit(symbol); }
    }
  };

} // namespace tapis::attributes
