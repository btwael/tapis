//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <map>
#include <memory>
#include <set>
#include "termface/core/solver.hh"
#include "tapis/aggregation/plan.hh"
#include "tapis/attributes/attribute.hh"
#include "tapis/diagramization/array_family.hh"
#include "tapis/diagramization/pass.hh"

namespace tapis::diagramization {

  //*-- LazyQuantification
  /// Project an entire prefix together. For nested blocks the choices of
  /// inner witnesses depend on the observations of the outer blocks.
  class LazyQuantification final: public Pass {
  public:
    LazyQuantification(QuantifierManager &manager, bool quantify, const std::vector<const Predicate *> &right);

    //*- methods

    void enable_endpoints(const aggregation::Plan &plan, unsigned long width, bool outer);

    void transform(Problem &problem) override;

    /// A new scalar peer can split a previously uniform observation class.
    /// Return the previously cached points whose projections have changed.
    ice::Datapoints prepare(const ice::DatapointSet &sample, const attributes::Attributes &tests) override;

    z3::expr project(const ice::Datapoint *source, const Predicate *predicate, const ice::DatapointValues &values,
                     const Next &next) const override;

    void lift(ice::Hypothesis &hypothesis) const override;

    bool refine(const ice::DatapointSet &sample) override;

  private:
    using Prefix = std::vector<ArrayFamily>;
    using Signature = std::vector<bool>;

    QuantifierManager &_manager;
    std::unique_ptr<termface::core::Solver> _solver;
    bool _quantify;
    std::set<const Predicate *> _right;
    std::map<const Predicate *, Prefix> _prefixes;
    std::map<const Predicate *, const Predicate *> _sources;
    std::map<const Predicate *, std::vector<termface::core::Expr>> _selected, _columns;
    unsigned long _initial_width = 0, _endpoint_width = 0;
    bool _outer = false;

    struct Group {
      ice::Datapoints peers;
      std::map<const Predicate *, std::map<Signature, ice::DatapointValues>> representatives;
    };

    std::map<const Predicate *, std::vector<termface::core::Expr>> _tests;
    std::map<const ice::Datapoint *, std::shared_ptr<Group>> _groups;
  };

} // namespace tapis::diagramization
