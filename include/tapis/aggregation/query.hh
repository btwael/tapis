//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <vector>
#include "tapis/aggregation/term.hh"
#include "termface/core/solver.hh"

namespace tapis::aggregation {

  //*-- Query
  /// Native aggregates are Tapis symbols. Collect their uses after instantiating
  /// a clause, so that each check defines only the observations it needs.
  class Query {
  public:
    explicit Query(const termface::core::Expr &formula);

    //*- properties

    inline bool empty() const { return _uses.empty(); }

    //*- methods

    /// A predicate may ignore an argument that the model extractor still needs.
    void observe(const termface::core::Expr &expression);

    termface::core::CheckResult check(termface::core::Solver &solver, unsigned long *queries = nullptr,
                                      std::vector<termface::core::Expr> preferences = {}) const;

  private:
    struct Use {
      Term term;
      std::vector<termface::core::Expr> variables;

      termface::core::Expr close(termface::core::Expr formula) const;
    };

    termface::core::Expr _formula;
    std::vector<Use> _uses;
    bool _aggregate_arguments = false;
  };

} // namespace tapis::aggregation
