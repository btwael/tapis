//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "hcvc/utils/to_smtlib.hh"

#include <iostream>
#include "tapis/hcvc_to_problem.hh"
#include "tapis/problem_io.hh"

namespace hcvc {

  //*-- ToSMTLIB
  ToSMTLIB::ToSMTLIB(hcvc::ClauseSet &clauses)
      : _clauses(clauses) {}

  void ToSMTLIB::transform() {
    termface::core::Context context;
    tapis::write_smtlib(tapis::to_problem(_clauses, context), std::cout);
  }

}
