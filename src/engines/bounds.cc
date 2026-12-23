//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/bounds.hh"

namespace tapis {

  BoundManager _bound_manager;

  //*-- get_bounds()
  BoundManager &get_bounds() { return _bound_manager; }

} // namespace tapis
