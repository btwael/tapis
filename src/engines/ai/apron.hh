//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <cstddef>
#include <gmpxx.h>
#include <vector>
#include "tapis/engines/options.hh"

// Keep the C++17 APRON bindings separate from the C++23 Termface interface.
namespace tapis::ai::numeric {

  //*-- Constraint
  /// The final coefficient is the constant. Compare the linear form to zero.
  using LinearForm = std::vector<mpz_class>;

  enum class Relation {
    equal,
    greater_equal,
    greater
  };

  struct Constraint {
    LinearForm form;
    Relation relation;
  };

  //*-- Application
  /// Each occurrence gets consecutive local dimensions for its tracked arguments.
  struct Application {
    std::size_t predicate;
    std::size_t offset;
  };

  //*-- Rule
  struct Rule {
    std::size_t dimensions;
    std::vector<Constraint> guard;
    std::vector<Application> body;
    Application head;
  };

  //*-- Program
  struct Program {
    std::vector<std::size_t> arities;
    std::vector<Rule> rules;
    std::size_t iterations;
  };

  //*-- Invariant
  struct Invariant {
    bool bottom;
    std::vector<Constraint> constraints;
  };

  std::vector<Invariant> analyze(const Program &program, AbsIntDomain domain, bool &converged);

}
