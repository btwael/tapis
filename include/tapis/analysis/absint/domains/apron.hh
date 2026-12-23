//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/analysis/absint/domain.hh"

namespace tapis::analysis::absint {

  //*-- ApronDomain
  class ApronDomain: public AbstractDomain {
  public:
    enum class Kind { box, oct, polka };

    /// Own a numerical manager without exposing APRON in the public interface.
    ApronDomain(Kind kind, termface::core::Context &context);

    ~ApronDomain() override;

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
    struct Implementation;

    //*- methods

    Value _abstract(const termface::core::Expr &formula, const Variables &variables, bool negative) const;

    std::shared_ptr<Implementation> _implementation;
    termface::core::Context &_context;
  };

} // namespace tapis::analysis::absint
