//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/engines/attributes/enumerator.hh"

namespace tapis::HornICE::qdt {

  //*-- UpperBoundEnumerator
  class UpperBoundEnumerator: public FiniteEnumerator {
  public:
    using FiniteEnumerator::FiniteEnumerator;

  private:
    void generate() override {
      for_each_pair([&](const auto &x, const auto &y) {
        emit(context().le(x, y));
        emit(context().le(y, x));
      });
    }
  };

  //*-- StrictUpperBoundEnumerator
  class StrictUpperBoundEnumerator: public FiniteEnumerator {
  public:
    using FiniteEnumerator::FiniteEnumerator;

  private:
    void generate() override {
      for_each_pair([&](const auto &x, const auto &y) {
        emit(context().lt(x, y));
        emit(context().lt(y, x));
      });
    }
  };

} // namespace tapis::HornICE::qdt
