//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "hcvc/utils/to_smtlib.hh"

#include <iostream>
#include "tapis/problem_io.hh"

namespace hcvc {

  //*-- ToSMTLIB
  ToSMTLIB::ToSMTLIB(hcvc::ClauseSet &clauses)
      : _clauses(clauses) {}

  void ToSMTLIB::transform() {
    tapis::write_smtlib(_clauses, std::cout);
  }

}
