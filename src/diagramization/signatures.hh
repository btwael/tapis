//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <functional>
#include "termface/core/solver.hh"
#include "tapis/diagramization/array_family.hh"
#include "tapis/ice/datapoint.hh"

namespace tapis::diagramization {

  //*-- SignatureDiscovery
  /// A fixed decision tree cannot distinguish tuples with identical test
  /// outcomes. Enumerate these finite classes over the full index domain.
  class SignatureDiscovery {
  public:
    using Signature = std::vector<bool>;
    using Label = std::function<z3::expr(const Signature &, const termface::core::Model &)>;

    SignatureDiscovery(termface::core::Solver &solver, const std::vector<ArrayFamily> &prefix,
                       const ice::DatapointValues &values);

    //*- methods

    z3::expr classify(z3::context &context, const std::vector<termface::core::Expr> &tests, const Label &label) const;

  private:
    termface::core::Solver &_solver;
    termface::core::Context &_context;
    const std::vector<ArrayFamily> &_prefix;
    std::vector<termface::core::Expr> _domains;
  };

} // namespace tapis::diagramization
