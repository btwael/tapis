//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <string>
#include "tapis/problem.hh"

namespace tapis::fe::smtlib {

  /// Elaborate one SMT-LIB Horn problem using the caller's Termface context.
  Problem parse(termface::core::Context &context, std::string source, const std::string &filename = "<input>");

  Problem parse_file(termface::core::Context &context, const std::string &filename);

} // namespace tapis::fe::smtlib
