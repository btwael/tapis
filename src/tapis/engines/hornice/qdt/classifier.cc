//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/hornice/qdt/classifier.hh"

namespace tapis::HornICE::qdt {

  //*-- Classifier
  Classifier::Classifier(std::set<const Predicate *> predicates,
                         QuantifierManager &quantifier_manager)
      : _predicates(std::move(predicates)),
        _quantifier_manager(quantifier_manager) {}

  Classifier::~Classifier() = default;

}
