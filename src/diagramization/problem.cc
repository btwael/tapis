//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/diagramization/problem.hh"

#include <utility>

namespace tapis::diagramization {

  //*-- Problem
  Problem::Problem(const tapis::Problem &problem) {
    for(const auto &predicate: problem.predicates()) {
      const auto &view = predicate.view();
      _views.try_emplace(&predicate, view.dimensions, view.buckets);
    }
  }

  void Problem::replace(const Predicate *predicate, const Predicate *left, const Predicate *right) {
    auto view = std::move(_views.at(predicate));
    _views.erase(predicate);
    if(!view.source) { view.source = predicate; }
    _views.emplace(left, view);
    _views.emplace(right, std::move(view));
  }

} // namespace tapis::diagramization
