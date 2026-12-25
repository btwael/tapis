//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/problem.hh"
#include "termface/smtlib/interpreter.hh"

namespace tapis::fe::smtlib {

  Problem make_problem(termface::core::Context &context, const std::vector<termface::core::Expr> &symbols,
                       const std::vector<termface::smtlib::Assertion> &assertions);

} // namespace tapis::fe::smtlib
