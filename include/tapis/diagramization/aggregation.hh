//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <map>
#include <memory>
#include <vector>
#include "tapis/aggregation/plan.hh"
#include "tapis/diagramization/pass.hh"

namespace tapis::diagramization {

  //*-- Aggregation
  /// Project a concrete array to scalar observations before ArrayElimination.
  /// Dimensions are the aggregate terms themselves. Quantification lifts any
  /// indices and element accessors in those terms along with the other tests.
  class Aggregation final: public Pass {
  public:
    Aggregation(const tapis::Problem &problem, const aggregation::Plan &plan);

    ~Aggregation() override;

    //*- methods

    void transform(Problem &problem) override;

    z3::expr project(const ice::Datapoint *source, const Predicate *predicate, const ice::DatapointValues &values,
                     const Next &next) const override;

    bool refine(const ice::DatapointSet &sample) override;

  private:
    class Array;
    class Candidates;

    aggregation::Plan _plan;
    std::unique_ptr<Candidates> _candidates;
    std::map<const Predicate *, std::vector<Array>> _arrays;
    bool _expanded = false;
    bool _can_refine = false;
  };

} // namespace tapis::diagramization
