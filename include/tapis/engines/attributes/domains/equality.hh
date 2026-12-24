//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/engines/attributes/enumerator.hh"

namespace tapis::HornICE::qdt {

  //*-- EqualityEnumerator
  class EqualityEnumerator: public FiniteEnumerator {
  public:
    using FiniteEnumerator::FiniteEnumerator;

  private:
    void generate() override {
      for_each_pair([&](const auto &x, const auto &y) { emit(context().eq(x, y)); });
    }
  };

} // namespace tapis::HornICE::qdt
