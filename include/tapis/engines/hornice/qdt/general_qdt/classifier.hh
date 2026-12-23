//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <memory>
#include "hcvc/clause/set.hh"
#include "tapis/engines/attributes/attribute.hh"
#include "tapis/engines/hornice/qdt/classifier.hh"

namespace tapis::HornICE::qdt::GeneralQDT {

  //*-- Classifier
  class Classifier: public qdt::Classifier {
  public:
    Classifier(const hcvc::ClauseSet &clause_set, std::set<const hcvc::Predicate *> predicates,
               QuantifierManager &quantifier_manager);

    ~Classifier() override;

    //*- methods

    void resetup_attributes(const LearningViews &views) override;

    std::optional<std::unordered_map<const hcvc::Predicate *, hcvc::Expr>>
    classify(DatapointSet &sample) override;

  private:
    std::unique_ptr<AttributeSynthesizer> _attr_synthesizer;

    //*- methods

    bool are_attributes_sufficient(DatapointSet &working_set);

    std::optional<std::unordered_map<const hcvc::Predicate *, hcvc::Expr>>
    learn(DatapointSet &working_set);

    double gain(const Attribute *attribute, const Datapoints &pos, const Datapoints &neg, const Datapoints &unclass);
  };

}
