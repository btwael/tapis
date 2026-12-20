//
// Copyright (c) 2022 Wael-Amine Boutglay
//

#pragma once

#include <functional>
#include <set>
#include <unordered_map>
#include "hcvc/module.hh"
#include "tapis/engines/hornice/datapoint.hh"

namespace tapis::HornICE {

  //*-- LambdaDefinition
  class LambdaDefinition {
  public:
    LambdaDefinition(const hcvc::Predicate *predicate, hcvc::Expr body);

    //*- properties

    inline const hcvc::Predicate *predicate() const {
      return _predicate;
    }

    inline const hcvc::Expr &body() const {
      return _body;
    }

    const hcvc::Predicate *_predicate;
    hcvc::Expr _body;
  };

  //*-- Hypothesis
  using Hypothesis = std::unordered_map<const hcvc::Predicate *, LambdaDefinition>;

  //*-- Teacher
  class Teacher {
  public:
    Teacher(const hcvc::ClauseSet &clauses, DatapointManager &datapoints);

    //*- methods

    DatapointConstraints check(const Hypothesis &hypothesis);

  private:
    std::set<const hcvc::Clause *> _clauses;
    DatapointManager &_datapoints;

    //*- methods

    const DatapointConstraint *
    _check(const hcvc::Clause *clause, const Hypothesis &hypothesis,
           const std::function<hcvc::Expr(const hcvc::Expr &)> &size_restriction_func,
           const std::function<hcvc::Expr(const hcvc::Expr &)> &array_restriction_func);

    DatapointConstraints
    _check(const Hypothesis &hypothesis,
           const std::function<hcvc::Expr(const hcvc::Expr &)> &size_restriction_func,
           const std::function<hcvc::Expr(const hcvc::Expr &)> &array_restriction_func);

    bool _check(const Hypothesis &hypothesis);
  };

}
