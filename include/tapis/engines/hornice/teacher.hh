//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <unordered_map>
#include "tapis/engines/hornice/datapoint.hh"
#include "tapis/problem.hh"

namespace tapis::HornICE {

  //*-- LambdaDefinition
  class LambdaDefinition {
  public:
    LambdaDefinition(const Predicate *predicate, termface::core::Expr body, bool guarded_indices = false);

    //*- properties

    inline const Predicate *predicate() const { return _predicate; }

    inline const termface::core::Expr &body() const { return _body; }

    //*- methods

    termface::core::Expr bounded_body(unsigned long max_size) const;

  private:
    const Predicate *_predicate;
    termface::core::Expr _body;
    bool _guarded_indices;
  };

  //*-- Hypothesis
  using Hypothesis = std::unordered_map<const Predicate *, LambdaDefinition>;

  //*-- Teacher
  class Teacher {
  public:
    Teacher(const Problem &problem, DatapointManager &datapoints);

    //*- methods

    DatapointConstraints check(const Hypothesis &hypothesis);

  private:
    const Problem &_problem;
    DatapointManager &_datapoints;

    //*- methods

    const DatapointConstraint *_check(const CHCClause &clause, const Hypothesis &hypothesis, bool bound_values);

    DatapointConstraints _check(const Hypothesis &hypothesis, bool bound_values);

    bool _is_inductive(const Hypothesis &hypothesis);
  };

} // namespace tapis::HornICE
