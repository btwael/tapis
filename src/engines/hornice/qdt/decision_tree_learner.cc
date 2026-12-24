//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/hornice/qdt/decision_tree_learner.hh"

#include "tapis/engines/hornice/qdt/decision_tree.hh"

namespace tapis::HornICE::qdt {

  //*-- DecisionTreeLearner
  DecisionTreeLearner::DecisionTreeLearner(z3::context &context, QuantifierManager &manager, const LearningViews &views)
      : _manager(manager), _attributes(std::make_unique<AttributeSynthesizer>(manager, views)), _sample(context) {}

  bool DecisionTreeLearner::add_constraints(const DatapointConstraints &constraints) {
    return _sample.add_constraints(constraints);
  }

  std::optional<Hypothesis> DecisionTreeLearner::learn() {
    DecisionTree tree;
    while(true) {
      auto result = tree.learn(_sample, _attributes->attributes());
      if(auto formulas = std::get_if<TreeFormulas>(&result)) {
        Hypothesis hypothesis;
        for(const auto &[predicate, formula]: *formulas) {
          hypothesis.emplace(predicate, LambdaDefinition(predicate, formula));
        }
        return hypothesis;
      }

      auto groups = std::get_if<UnresolvedGroups>(&result);
      if(!groups || !_attributes->refine(*groups)) { return std::nullopt; }
    }
  }

  void DecisionTreeLearner::reset(const LearningViews &views) {
    _attributes = std::make_unique<AttributeSynthesizer>(_manager, views);
    _sample.clear();
  }

} // namespace tapis::HornICE::qdt
