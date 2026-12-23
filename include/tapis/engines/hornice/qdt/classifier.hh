//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <map>
#include <optional>
#include <set>
#include "tapis/engines/buckets.hh"
#include "tapis/engines/hornice/datapoint.hh"
#include "tapis/engines/hornice/qdt/quantifier.hh"

namespace tapis::HornICE::qdt {

  //*-- Classifier
  class Classifier {
  public:
    Classifier(std::set<const Predicate *> predicates,
               QuantifierManager &quantifier_manager);

    virtual ~Classifier();

    //*- properties

    inline std::set<const Predicate *> predicates() const {
      return _predicates;
    }

    inline QuantifierManager &quantifier_manager() const {
      return _quantifier_manager;
    }

    //*- methods

    virtual void resetup_attributes(const LearningViews &views) = 0;

    virtual std::optional<std::unordered_map<const Predicate *, termface::core::Expr>>
    classify(DatapointSet &sample) = 0;

  private:
    std::set<const Predicate *> _predicates;
    QuantifierManager &_quantifier_manager;
  };

}
