//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <set>
#include <stdexcept>
#include <string>
#include "tapis/problem.hh"

namespace tapis::fe::c {

  //*-- UnsupportedConstruct
  class UnsupportedConstruct: public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
  };

  //*-- Options
  enum class Weakness {
    assertion_violation,
    specification_violation,
    buffer_over_read,
    buffer_under_read,
    buffer_over_write,
    buffer_under_write
  };

  struct Options {
    bool quantify_for_assert = true;
    std::set<Weakness> weaknesses{Weakness::assertion_violation, Weakness::specification_violation};
  };

  /// Materialize the C verification assumptions before rewriting predicate occurrences.
  Problem with_domain_constraints(const Problem &problem);

  /// The caller owns the Termface context. The problem retains no Clang nodes.
  Problem compile(termface::core::Context &context, const std::string &source, const std::string &filename,
                  const Options &options = {});

  Problem compile_file(termface::core::Context &context, const std::string &filename, const Options &options = {});

} // namespace tapis::fe::c
