//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <iosfwd>

namespace hcvc {
  class ClauseSet;
}

namespace tapis {

  class Problem;

  void write_smtlib(const Problem &problem, std::ostream &out);

  void print_problem_info(const Problem &problem, std::ostream &out);

  // The C++17 driver uses these entry points without including Termface headers.
  void write_smtlib(const hcvc::ClauseSet &clauses, std::ostream &out);

  void print_problem_info(const hcvc::ClauseSet &clauses, std::ostream &out);

}
