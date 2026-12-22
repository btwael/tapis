//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/engines/hornice/learner.hh"
#include "tapis/engines/hornice/qdt/decision_tree_learner.hh"
#include "tapis/engines/hornice/qdt/diagram.hh"

namespace tapis::HornICE::qdt {

  //*-- Learner
  class Learner: public tapis::HornICE::Learner {
  public:
    Learner(QuantifierManager &quantifier_manager, Classifier &classifier, bool quantify = true);

    //*- methods

    LearningResult synthesize(const DatapointConstraints &counterexamples) override;

  private:
    DatapointSet _source_set;
    DiagramPipeline _diagramization;
    DecisionTreeLearner _decision_tree;
  };

}
