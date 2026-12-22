//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/hornice/qdt/learner.hh"

#include <iostream>
#include <memory>
#include <utility>
#include "tapis/engines/hornice/qdt/diagramization/array_elimination.hh"
#include "tapis/engines/hornice/qdt/diagramization/universal.hh"

namespace tapis::HornICE::qdt {

  //*-- Learner
  Learner::Learner(QuantifierManager &quantifier_manager, Classifier &classifier, bool quantify)
      : _source_set(_context),
        _diagramization(_context),
        _decision_tree(classifier, _context) {
    _diagramization.add(std::make_unique<UniversalDiagramization>(quantifier_manager, quantify));
    _diagramization.add(std::make_unique<ArrayEliminationDiagramization>());
  }

  LearningResult Learner::synthesize(const DatapointConstraints &counterexamples) {
    // Only a contradiction in the concrete sample establishes unsafety.
    if(!_source_set.add_constraints(counterexamples)) {
      return LearningFailure::inconsistent;
    }

    auto pending = &counterexamples;
    while(!_decision_tree.add_constraints(_diagramization.reduce(*pending))) {
      if(!_diagramization.refine(_source_set)) {
        return LearningFailure::insufficient;
      }

      // Release cached attribute evaluations before discarding their diagrams.
      // All previous counterexamples must be projected with the new indices.
      _decision_tree.reset();
      _diagramization.clear();
      pending = &_source_set.constraints();
    }

#ifndef NDEBUG
    std::cout << "Datapoints: " << _source_set.datapoints().size() << " - Diagrams: "
              << _decision_tree.sample().datapoints().size() << "\n";
#endif
    auto hypothesis = _decision_tree.learn();
    if(!hypothesis) {
      return LearningFailure::insufficient;
    }

    _diagramization.lift(*hypothesis);
#ifndef NDEBUG
    for(const auto &[predicate, definition]: *hypothesis) {
      std::cout << "    -" << predicate->name() << ": " << definition.body() << "\n";
    }
#endif
    return std::move(*hypothesis);
  }

}
