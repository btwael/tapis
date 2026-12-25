//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <memory>
#include <unordered_map>
#include <vector>
#include "tapis/diagramization/pass.hh"

namespace tapis::diagramization {

  //*-- Pipeline
  /// Only the final tuples need Boolean symbols in the learner's Z3 context.
  class Pipeline {
  public:
    explicit Pipeline(z3::context &context);

    //*- methods

    void add(std::unique_ptr<Pass> pass);

    /// Prepare the target views and source mappings before reducing or lifting.
    /// Repeat after a change of aliases or quantifier count.
    LearningViews project_views(const tapis::Problem &problem) const;

    bool observe(const ice::DatapointConstraints &constraints);

    /// Substitute each source label with its projected Boolean formula.
    ice::DatapointConstraints reduce(const ice::DatapointConstraints &constraints);

    /// Lift the learned definitions in reverse projection order.
    void lift(ice::Hypothesis &hypothesis) const;

    bool refine(ice::DatapointSet &sample);

    /// Discard projections and reduced constraints when the quantifiers change.
    void clear();

    /// Update test-dependent partitions. Replay if old observations changed.
    bool prepare(const ice::DatapointSet &sample, const attributes::Attributes &tests);

  private:
    std::vector<std::unique_ptr<Pass>> _passes;
    ice::DatapointManager _manager;

    struct Projection {
      z3::expr formula;
      ice::Datapoints points;
    };

    std::unordered_map<const ice::Datapoint *, Projection> _cache;

    //*- methods

    const Projection &project(const ice::Datapoint *source);

    const ice::DatapointConstraint *reduce_constraint(const ice::DatapointConstraint *constraint);
  };

} // namespace tapis::diagramization
