//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>
#include "tapis/engines/buckets.hh"
#include "tapis/engines/hornice/datapoint.hh"
#include "tapis/engines/hornice/hypothesis.hh"

namespace tapis::HornICE::qdt {

  //*-- Diagramization
  /// A pass emits zero or more tuples for each input tuple.
  class Diagramization {
  public:
    using Emit = std::function<void(const DatapointValues &)>;

    virtual ~Diagramization() = default;

    //*- methods

    virtual void project_view(const Predicate *predicate, LearningView &view) const = 0;

    virtual void project(const Predicate *predicate, const DatapointValues &values, const Emit &emit) const = 0;

    virtual LambdaDefinition lift(const LambdaDefinition &definition) const;

    /// Return true if new evidence invalidates a projection of earlier samples.
    virtual bool observe(const DatapointConstraints &constraints);

    virtual bool refine();
  };

  //*-- DiagramPipeline
  /// Only the final tuples need Boolean symbols in the learner's Z3 context.
  class DiagramPipeline {
  public:
    explicit DiagramPipeline(z3::context &context);

    //*- methods

    void add(std::unique_ptr<Diagramization> pass);

    /// Apply the same passes to the signature and the concrete tuples.
    LearningViews project_views(const Problem &problem) const;

    bool observe(const DatapointConstraints &constraints);

    /// Replace each source symbol by the conjunction of its projected symbols.
    DatapointConstraints reduce(const DatapointConstraints &constraints);

    /// Lift the learned definitions in reverse projection order.
    void lift(Hypothesis &hypothesis) const;

    bool refine(DatapointSet &sample);

    /// Discard projections and reduced constraints when the quantifiers change.
    void clear();

  private:
    std::vector<std::unique_ptr<Diagramization>> _passes;
    DatapointManager _manager;
    std::unordered_map<const Datapoint *, Datapoints> _cache;

    //*- methods

    const Datapoints &get_diagrams(const Datapoint *source);

    const DatapointConstraint *reduce(const DatapointConstraint *constraint);
  };

} // namespace tapis::HornICE::qdt
