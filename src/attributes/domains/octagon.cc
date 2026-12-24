//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/attributes/domains/octagon.hh"

namespace tapis::attributes {

  //*-- OctagonEnumerator
  Enumerator::Terms OctagonEnumerator::build_bases() const {
    Terms bases;
    for_each_pair([&](const auto &x, const auto &y) {
      auto negative_x = context().neg(x);
      auto negative_y = context().neg(y);
      bases.push_back(context().add(x, y));
      if(!_same_sign_only) {
        bases.push_back(context().add(x, negative_y));
        bases.push_back(context().add(negative_x, y));
      }
      bases.push_back(context().add(negative_x, negative_y));
    });
    return bases;
  }

} // namespace tapis::attributes
