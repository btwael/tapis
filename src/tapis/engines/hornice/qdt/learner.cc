//
// Copyright (c) 2022 Wael-Amine Boutglay
//

#include "tapis/engines/hornice/qdt/learner.hh"

namespace tapis::HornICE::qdt {

  //*-- Learner
  Learner::Learner(QuantifierManager &quantifier_manager, Classifier &classifier, bool quantify)
      : _quantify(quantify),
        _quantifier_manager(quantifier_manager),
        _classifier(classifier),
        _source_set(_context),
        _diagramization(quantifier_manager, _context),
        _diagram_set(_context) {}

  LearningResult Learner::synthesize(const DatapointConstraints &counterexamples) {
    // Only a contradiction in the concrete sample establishes unsafety.
    if(!_source_set.add_constraints(counterexamples)) {
      return LearningFailure::inconsistent;
    }

    auto pending = &counterexamples;
    while(true) {
      DatapointConstraints reduced;
      reduced.reserve(pending->size());
      for(auto constraint: *pending) {
        reduced.push_back(_diagramization.reduce(constraint));
      }
      if(_diagram_set.add_constraints(reduced)) {
        break;
      }

      // A universal projection with no valid index tuples is always true,
      // regardless of the number of indices used in subsequent refinements.
      Datapoints empty;
      for(auto point: _source_set.datapoints()) {
        if(_diagramization.get_diagrams(point).empty()) {
          empty.push_back(point);
        }
      }
      if(!empty.empty() && !_source_set.sat(empty, Classification::positive)) {
        return LearningFailure::insufficient;
      }

#ifndef NDEBUG
      std::cout << "Number of quantifier variables incremented\n";
#endif
      _quantifier_manager.increase(1);
      _classifier.resetup_attributes();
      _diagram_set.clear();
      _diagramization.clear();
      pending = &_source_set.constraints();
    }

#ifndef NDEBUG
    std::cout << "Datapoints: " << _source_set.datapoints().size() << " - Diagrams: "
              << _diagram_set.datapoints().size() << "\n";
#endif
    auto solution = _classifier.classify(_diagram_set);
    if(!solution) {
      return LearningFailure::insufficient;
    }

    Hypothesis hypothesis;
    for(const auto &[predicate, formula]: *solution) {
      auto body = _quantifier_manager.quantify(predicate, formula, !_quantify);
      hypothesis.emplace(predicate, LambdaDefinition(predicate, body, _quantify));
#ifndef NDEBUG
      std::cout << "    -" << predicate->name() << ": " << hypothesis.at(predicate).body() << "\n";
#endif
    }
    return hypothesis;
  }

}
