//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <map>
#include "tapis/engines/hornice/qdt/diagram.hh"

namespace tapis::HornICE::qdt {

  //*-- EqualityDiagramization
  /// Representatives are original parameters. The teacher strengthens the
  /// lifted hypothesis with the preanalysis invariant outside the quantifiers.
  class EqualityDiagramization final: public Diagramization {
  public:
    explicit EqualityDiagramization(const std::map<const hcvc::Predicate *, hcvc::Expr> &invariants);

    //*- methods

    void project_view(const hcvc::Predicate *predicate, LearningView &view) const override;

    void project(const hcvc::Predicate *predicate, const DatapointValues &values, const Emit &emit) const override;

    bool observe(const DatapointConstraints &constraints) override;

  private:
    std::map<const hcvc::Predicate *, LearningView::Aliases> _aliases;
  };

}
