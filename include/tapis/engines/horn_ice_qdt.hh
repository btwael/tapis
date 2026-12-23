//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/engines/engine.hh"

namespace tapis {

  //*-- HornICEQDT
  class HornICEQDT: public Engine {
  public:
    explicit HornICEQDT(const Problem &problem);

    ~HornICEQDT() override;

    //*- methods

    VerificationResult solve() override;
  };

} // namespace tapis
