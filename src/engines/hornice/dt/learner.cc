//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/hornice/dt/learner.hh"

#include "tapis/engines/hornice/dt/decision_tree.hh"

namespace tapis::HornICE::dt {

  //*-- Learner
  Learner::Learner(z3::context &context, AttributeSource &source) : _source(source), _sample(context) {}

  bool Learner::add_constraints(const DatapointConstraints &constraints) {
    return _sample.add_constraints(constraints);
  }

  std::optional<Hypothesis> Learner::learn() {
    DecisionTree tree;
    while(true) {
      auto result = tree.learn(_sample, _source.attributes());
      if(auto formulas = std::get_if<TreeFormulas>(&result)) {
        Hypothesis hypothesis;
        for(const auto &[predicate, formula]: *formulas) {
          hypothesis.emplace(predicate, LambdaDefinition(predicate, formula));
        }
        return hypothesis;
      }

      auto groups = std::get_if<UnresolvedGroups>(&result);
      if(!groups || !_source.refine(*groups)) { return std::nullopt; }
    }
  }

  void Learner::reset() {
    _sample.clear();
    for(const auto &[predicate, tests]: _source.attributes()) {
      for(auto test: tests) { test->clear_evaluations(); }
    }
  }

} // namespace tapis::HornICE::dt
