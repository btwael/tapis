//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/diagramization/pass.hh"

namespace tapis::diagramization {

  //*-- Pass
  void Pass::transform(Problem &problem) {
    for(auto &[predicate, view]: problem.views()) {
      auto source = view.source;
      project_view(source ? source : predicate, view);
      view.source = source;
    }
  }

  void Pass::project_view(const Predicate *, LearningView &) const {}

  void Pass::lift(ice::Hypothesis &) const {}

  bool Pass::observe(const ice::DatapointConstraints &) { return false; }

  ice::Datapoints Pass::prepare(const ice::DatapointSet &, const attributes::Attributes &) { return {}; }

  bool Pass::refine(const ice::DatapointSet &) { return false; }

} // namespace tapis::diagramization
