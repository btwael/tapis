//
// Copyright (c) 2022 Wael-Amine Boutglay
//

#pragma once

#include "tapis/engines/hornice/learner.hh"
#include "tapis/engines/hornice/qdt/classifier.hh"
#include "tapis/engines/hornice/qdt/diagram.hh"

namespace tapis::HornICE::qdt {

  //*-- Learner
  class Learner: public tapis::HornICE::Learner {
  public:
    Learner(QuantifierManager &quantifier_manager, Classifier &classifier, bool quantify = true);

    //*- methods

    LearningResult synthesize(const DatapointConstraints &counterexamples) override;

  private:
    bool _quantify;
    QuantifierManager &_quantifier_manager;
    Classifier &_classifier;

    DatapointSet _source_set;
    Diagramization _diagramization;
    DatapointSet _diagram_set;
  };

}
