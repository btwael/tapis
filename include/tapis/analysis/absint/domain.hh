//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <memory>
#include <set>
#include <unordered_map>
#include "tapis/options.hh"
#include "termface/core/context.hh"

namespace tapis::analysis::absint {

  /// Dimensions are identified by expression identity, independently of printed names.
  using Variables = std::set<termface::core::Expr>;

  //*-- AbstractValue
  class AbstractValue {
  public:
    virtual ~AbstractValue() = default;
  };

  //*-- AbstractDomain
  class AbstractDomain {
  public:
    using Value = std::unique_ptr<AbstractValue>;
    using Renaming = std::unordered_map<termface::core::Expr, termface::core::Expr>;

    /// Export may forget constraints. Only an exact formula preserves the
    /// inductiveness established by convergence of the abstract states.
    struct Formula {
      termface::core::Expr formula;
      bool exact = false;
    };

    virtual ~AbstractDomain() = default;

    //*- methods

    /// Select parameters this domain can observe. Numerical domains may observe an
    /// array through its length.
    virtual Variables select(const Variables &variables) const = 0;

    /// Construct the empty state over the requested variables.
    virtual Value bottom(const Variables &variables) const = 0;

    /// Recognize the domain's empty state without consulting a theory solver.
    virtual bool is_bottom(const AbstractValue &value) const = 0;

    /// Soundly overapproximate the formula, forgetting unsupported information.
    virtual Value abstract_formula(const termface::core::Expr &formula, const Variables &variables) const = 0;

    /// Overapproximate intersection of states with the same variable space.
    virtual Value meet(const AbstractValue &left, const AbstractValue &right) const = 0;

    /// Overapproximate union of states with the same variable space.
    virtual Value join(const AbstractValue &left, const AbstractValue &right) const = 0;

    /// Accelerate an increasing sequence while preserving both arguments.
    virtual Value widen(const AbstractValue &previous, const AbstractValue &next) const = 0;

    /// Establish inclusion between states from this domain instance.
    virtual bool leq(const AbstractValue &left, const AbstractValue &right) const = 0;

    /// Rename variables simultaneously using an injective mapping.
    virtual Value rename(const AbstractValue &value, const Renaming &renaming) const = 0;

    /// Forget unrequested variables and introduce missing ones unconstrained.
    virtual Value project(const AbstractValue &value, const Variables &variables) const = 0;

    /// Overapproximate the state over its variables; mark exact only when the
    /// formula describes the entire state, without losing any constraints.
    virtual Formula to_formula(const AbstractValue &value) const = 0;
  };

  /// Combine Boolean equalities with the selected numerical domain.
  std::unique_ptr<AbstractDomain> make_domain(AbsIntDomain kind, termface::core::Context &context);

} // namespace tapis::analysis::absint
