//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <map>
#include <utility>
#include "tapis/problem.hh"

namespace tapis {

  //*-- LearningView
  struct LearningView: View {
    using Aliases = std::map<termface::core::Expr, termface::core::Expr>;

    LearningView() = default;

    LearningView(std::vector<termface::core::Expr> dimensions, std::vector<BucketId> buckets)
        : View{std::move(dimensions), std::move(buckets)} {}

    /// Each omitted scalar maps directly to its surviving representative.
    Aliases aliases;

    /// Each selected array has its own tuple of inclusive aggregation endpoints.
    std::map<termface::core::Expr, std::vector<termface::core::Expr>> endpoints;
    std::vector<termface::core::Expr> endpoint_indices;

    /// A fresh learning predicate borrows its program terms from this declaration.
    const Predicate *source = nullptr;
  };

  using LearningViews = std::map<const Predicate *, LearningView>;

} // namespace tapis
