//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/dt/learner.hh"

#include "tapis/dt/decision_tree.hh"

namespace tapis::dt {

  //*-- Learner
  Learner::Learner(z3::context &context, attributes::AttributeSource &source) : _source(source), _sample(context) {}

  bool Learner::add_constraints(const ice::DatapointConstraints &constraints) {
    return _sample.add_constraints(constraints);
  }

  std::optional<ice::Hypothesis> Learner::learn(const std::function<bool()> &replay) {
    DecisionTree tree;
    while(true) {
      auto result = tree.learn(_sample, _source.attributes(), _source.preferences());
      if(auto formulas = std::get_if<TreeFormulas>(&result)) {
        ice::Hypothesis hypothesis;
        for(const auto &[predicate, formula]: *formulas) {
          hypothesis.emplace(predicate, ice::LambdaDefinition(predicate, formula));
        }
        return hypothesis;
      }

      auto groups = std::get_if<attributes::UnresolvedGroups>(&result);
      if(!groups || !_source.refine(*groups)) { return std::nullopt; }
      if(replay && !replay()) { return std::nullopt; }
    }
  }

  void Learner::reset() {
    _sample.clear();
    for(const auto &[predicate, tests]: _source.attributes()) {
      for(auto test: tests) { test->clear_evaluations(); }
    }
  }

} // namespace tapis::dt
