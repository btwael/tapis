//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/hornice/qdt/decision_tree_learner.hh"

namespace tapis::HornICE::qdt {

  //*-- DecisionTreeLearner
  DecisionTreeLearner::DecisionTreeLearner(Classifier &classifier, z3::context &context)
      : _classifier(classifier), _sample(context) {}

  bool DecisionTreeLearner::add_constraints(const DatapointConstraints &constraints) {
    return _sample.add_constraints(constraints);
  }

  std::optional<Hypothesis> DecisionTreeLearner::learn() {
    auto solution = _classifier.classify(_sample);
    if(!solution) { return std::nullopt; }

    Hypothesis hypothesis;
    for(const auto &[predicate, formula]: *solution) {
      hypothesis.emplace(predicate, LambdaDefinition(predicate, formula));
    }
    return hypothesis;
  }

  void DecisionTreeLearner::reset(const LearningViews &views) {
    _classifier.resetup_attributes(views);
    _sample.clear();
  }

} // namespace tapis::HornICE::qdt
