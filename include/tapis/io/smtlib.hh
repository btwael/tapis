//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <iosfwd>

namespace tapis {

  class Problem;

  void write_smtlib(const Problem &problem, std::ostream &out);

  void print_problem_info(const Problem &problem, std::ostream &out);

} // namespace tapis
