//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <map>
#include <vector>
#include "tapis/aggregation/plan.hh"
#include "tapis/diagramization/pass.hh"

namespace tapis::diagramization {

  //*-- Endpoints
  /// Existentially select cuts of the array, including its right boundary.
  /// Aggregate observations are computed after all remaining index blocks.
  class Endpoints final: public Pass {
  public:
    Endpoints(const aggregation::Plan &plan, unsigned long width);

    //*- properties

    inline unsigned long width() const { return _width; }

    //*- methods

    void transform(Problem &problem) override;

    z3::expr project(const ice::Datapoint *source, const Predicate *predicate, const ice::DatapointValues &values,
                     const Next &next) const override;

    void lift(ice::Hypothesis &hypothesis) const override;

    bool refine(const ice::DatapointSet &sample) override;

  private:
    struct Endpoint {
      termface::core::Expr variable, array, length;
    };

    aggregation::Plan _plan;
    unsigned long _width;
    std::map<const Predicate *, std::vector<Endpoint>> _endpoints;
    std::map<const Predicate *, std::vector<termface::core::Expr>> _selected;
  };

} // namespace tapis::diagramization
