//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/diagramization/array_elimination.hh"

#include <utility>

namespace tapis::diagramization {

  //*-- ArrayElimination
  void ArrayElimination::project_view(const Predicate *, LearningView &view) const {
    LearningView scalars;
    scalars.endpoints = std::move(view.endpoints);
    scalars.endpoint_indices = std::move(view.endpoint_indices);
    for(std::size_t i = 0; i < view.dimensions.size(); ++i) {
      const auto &sort = view.dimensions[i]->sort();
      if(!sort->is_array() && !sort->is_sized_array()) {
        scalars.dimensions.push_back(view.dimensions[i]);
        scalars.buckets.push_back(view.buckets.at(i));
      }
    }
    view = std::move(scalars);
  }

  z3::expr ArrayElimination::project(const ice::Datapoint *, const Predicate *predicate,
                                     const ice::DatapointValues &values, const Next &next) const {
    ice::DatapointValues scalars;
    scalars.reserve(values.size());
    for(const auto &[dimension, value]: values) {
      if(!value->is_sized_array() && !value->is_array()) { scalars.emplace(dimension, value); }
    }
    for(std::size_t i = 0; i < predicate->parameters().size(); ++i) {
      if(const auto &length = predicate->length(i)) { scalars.emplace(length, ice::dimension_value(values, length)); }
    }
    return next(predicate, scalars);
  }

} // namespace tapis::diagramization
