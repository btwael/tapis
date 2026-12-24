//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/diagramization/pass.hh"
#include "tapis/quantifier.hh"

namespace tapis::diagramization {

  //*-- Quantification
  /// Use the same quantifier for the Boolean projection and the lifted classifier.
  class Quantification: public Pass {
  public:
    Quantification(QuantifierManager &manager, termface::core::Quantifier kind, bool quantify = true)
        : _manager(manager), _kind(kind), _quantify(quantify) {}

    //*- methods

    void set_kind(const Predicate *predicate, termface::core::Quantifier kind);

    void transform(Problem &problem) override;

    z3::expr project(const ice::Datapoint *source, const Predicate *predicate, const ice::DatapointValues &values,
                     const Next &next) const override;

    void lift(ice::Hypothesis &hypothesis) const override;

    bool refine() override;

  private:
    std::map<const Predicate *, const Predicate *> _sources;
    std::map<const Predicate *, termface::core::Quantifier> _kinds;
    QuantifierManager &_manager;
    termface::core::Quantifier _kind;
    bool _quantify;

    //*- methods

    termface::core::Quantifier kind(const Predicate *predicate) const;
  };

} // namespace tapis::diagramization
