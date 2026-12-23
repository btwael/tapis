//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <memory>
#include "tapis/engines/attributes/new_attr_synthesizer.hh"
#include "tapis/engines/hornice/qdt/classifier.hh"

namespace tapis::HornICE::qdt::GeneralQDT {

  //*-- Classifier
  class Classifier: public qdt::Classifier {
  public:
    Classifier(std::set<const Predicate *> predicates, QuantifierManager &quantifier_manager);

    ~Classifier() override;

    //*- properties

    inline unsigned long initial_value_bound() const {
      return _attr_synthesizer ? _attr_synthesizer->initial_value_bound() : 0;
    }

    //*- methods

    void resetup_attributes(const LearningViews &views) override;

    std::optional<std::unordered_map<const Predicate *, termface::core::Expr>> classify(DatapointSet &sample) override;

  private:
    std::unique_ptr<NewAttributeSynthesizer> _attr_synthesizer;

    //*- methods

    bool are_attributes_sufficient(DatapointSet &working_set);

    std::optional<std::unordered_map<const Predicate *, termface::core::Expr>> learn(DatapointSet &working_set);

    double gain(const Attribute *attribute, const Datapoints &pos, const Datapoints &neg, const Datapoints &unclass);
  };

} // namespace tapis::HornICE::qdt::GeneralQDT
