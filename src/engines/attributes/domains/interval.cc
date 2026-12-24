//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/attributes/domains/interval.hh"

namespace tapis::HornICE::qdt {

  //*-- IntervalEnumerator
  Enumerator::Terms IntervalEnumerator::build_bases() const {
    Terms bases;
    for(const auto &term: terms()) {
      bases.push_back(term);
      bases.push_back(context().neg(term));
    }
    return bases;
  }

} // namespace tapis::HornICE::qdt
