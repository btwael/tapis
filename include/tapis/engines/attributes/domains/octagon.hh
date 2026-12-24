//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "bound.hh"

namespace tapis::HornICE::qdt {

  //*-- OctagonEnumerator
  class OctagonEnumerator: public BoundEnumerator {
  public:
    OctagonEnumerator(const Predicate *predicate, const Terms &terms, AttributeManager &manager, tf::Context &context,
                      bool same_sign_only = false)
        : BoundEnumerator(predicate, terms, manager, context), _same_sign_only(same_sign_only) {}

  private:
    bool _same_sign_only;

    //*- methods

    Terms build_bases() const override;
  };

} // namespace tapis::HornICE::qdt
