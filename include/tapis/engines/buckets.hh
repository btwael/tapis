//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <map>
#include <utility>
#include "tapis/bucket.hh"

namespace hcvc {
  class ClauseSet;
  class Predicate;
  class Variable;
}

namespace tapis {

  //*-- ParameterBuckets
  /// Keep the HCVC side independent of the lifetime of the Termface context.
  using ParameterBuckets = std::map<const hcvc::Predicate *, std::vector<BucketId>>;

  ParameterBuckets infer_buckets(const hcvc::ClauseSet &clauses);

  //*-- LearningView
  struct LearningView: BucketedView<const hcvc::Variable *> {
    using Aliases = std::map<const hcvc::Variable *, const hcvc::Variable *>;

    LearningView() = default;

    LearningView(std::vector<const hcvc::Variable *> dimensions, std::vector<BucketId> buckets)
        : BucketedView{std::move(dimensions), std::move(buckets)} {}

    /// Each omitted scalar maps directly to its surviving representative.
    Aliases aliases;
  };

  using LearningViews = std::map<const hcvc::Predicate *, LearningView>;

}
