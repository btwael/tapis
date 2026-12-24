//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "termface/core/solver.hh"
#include "tapis/ice/hypothesis.hh"

namespace tapis::ice {

  //*-- SearchBounds
  struct SearchBounds {
    unsigned long max_size = 2;
    unsigned long max_value = 0;
  };

  //*-- QueryMode
  enum class QueryMode { bounded_values, bounded_size, unbounded };

  //*-- ClauseQuery
  /// One hypothesis and one length bound. Only the element bound may
  /// increase between queries, so expanded definitions remain reusable.
  class ClauseQuery {
  public:
    ClauseQuery(const Problem &problem, const Hypothesis &hypothesis, const SearchBounds &bounds,
                termface::core::Solver &solver);

    //*- methods

    /// Only request a model for a bounded query. Unbounded checks may inline array definitions.
    termface::core::CheckResult check(const CHCClause &clause, QueryMode mode, termface::core::Model *model = nullptr);

  private:
    const Problem &_problem;
    const Hypothesis &_hypothesis;
    const SearchBounds &_bounds;
    termface::core::Solver &_solver;
    // The same predicate can occur in both polarities of a recursive clause.
    std::unordered_map<const Predicate *, termface::core::Expr> _bounded_antecedents;
    std::unordered_map<const Predicate *, termface::core::Expr> _bounded_heads;
    std::unordered_set<termface::core::Expr> _arrays;
    std::vector<termface::core::Expr> _elements;

    //*- methods

    termface::core::Expr _instantiate(const termface::core::Expr &atom, QueryMode mode,
                                      termface::core::Quantifier expand);

    void _constrain(const termface::core::Expr &atom, QueryMode mode);

    termface::core::Model _counterexample();
  };

} // namespace tapis::ice
