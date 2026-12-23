//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <string>
#include "compiler_session.hh"

namespace tapis::fe::c {

  class SymbolicStore;

  Expr parse_specification(const std::string &text, const SymbolicStore &store, tf::Context &context);

} // namespace tapis::fe::c
