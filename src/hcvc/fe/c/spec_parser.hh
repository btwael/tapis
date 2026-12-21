//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <string>
#include "hcvc/logic/term.hh"

namespace hcvc::fe::c {

  class SymbolicStore;

  hcvc::Expr parse_specification(const std::string &text, const SymbolicStore &store, hcvc::Context &context);

}
