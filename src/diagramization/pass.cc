//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/diagramization/pass.hh"

namespace tapis::diagramization {

  //*-- Pass
  ice::LambdaDefinition Pass::lift(const ice::LambdaDefinition &definition) const { return definition; }

  bool Pass::observe(const ice::DatapointConstraints &) { return false; }

  bool Pass::refine() { return false; }

} // namespace tapis::diagramization
