//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/engine.hh"

namespace tapis {

  //*-- Engine
  Engine::Engine(const Problem &problem) : _problem(problem) {}

  Engine::~Engine() = default;

} // namespace tapis
