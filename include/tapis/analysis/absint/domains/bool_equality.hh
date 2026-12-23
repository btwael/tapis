//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/analysis/absint/domain.hh"

namespace tapis::analysis::absint {

  //*-- BoolEqualityDomain
  class BoolEqualityDomain: public AbstractDomain {
  public:
    /// Track equalities, negated equalities, and constants without integer encodings.
    explicit BoolEqualityDomain(termface::core::Context &context);

    //*- methods

    Variables select(const Variables &variables) const override;

    Value bottom(const Variables &variables) const override;

    bool is_bottom(const AbstractValue &value) const override;

    Value abstract_formula(const termface::core::Expr &formula, const Variables &variables) const override;

    Value meet(const AbstractValue &left, const AbstractValue &right) const override;

    Value join(const AbstractValue &left, const AbstractValue &right) const override;

    Value widen(const AbstractValue &previous, const AbstractValue &next) const override;

    bool leq(const AbstractValue &left, const AbstractValue &right) const override;

    Value rename(const AbstractValue &value, const Renaming &renaming) const override;

    Value project(const AbstractValue &value, const Variables &variables) const override;

    Formula to_formula(const AbstractValue &value) const override;

  private:
    struct Identity {};
    struct State;

    //*- methods

    const State &_get(const AbstractValue &value) const;

    void _compatible(const State &left, const State &right) const;

    Value _abstract(const termface::core::Expr &formula, const Variables &variables, bool negative) const;

    Value _remap(const State &state, const Variables &variables, const Renaming &renaming) const;

    termface::core::Context &_context;
    std::shared_ptr<const Identity> _identity = std::make_shared<Identity>();
  };

} // namespace tapis::analysis::absint
