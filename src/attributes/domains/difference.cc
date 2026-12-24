//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/attributes/domains/difference.hh"

namespace tapis::attributes {

  //*-- DifferenceBoundEnumerator
  Enumerator::Terms DifferenceBoundEnumerator::build_bases() const {
    Terms bases;
    for_each_pair([&](const auto &x, const auto &y) {
      bases.push_back(context().sub(x, y));
      bases.push_back(context().sub(y, x));
    });
    return bases;
  }

} // namespace tapis::attributes
