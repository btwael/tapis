//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/hornice/qdt/diagramization/array_elimination.hh"

#include <utility>

namespace tapis::HornICE::qdt {

  //*-- ArrayEliminationDiagramization
  void ArrayEliminationDiagramization::project_view(const Predicate *, LearningView &view) const {
    LearningView scalars;
    for(std::size_t i = 0; i < view.dimensions.size(); ++i) {
      const auto &sort = view.dimensions[i]->sort();
      if(!sort->is_array() && !sort->is_sized_array()) {
        scalars.dimensions.push_back(view.dimensions[i]);
        scalars.buckets.push_back(view.buckets.at(i));
      }
    }
    view = std::move(scalars);
  }

  void ArrayEliminationDiagramization::project(const Predicate *, const DatapointValues &values,
                                               const Emit &emit) const {
    // Lengths and sampled reads are already scalar dimensions.
    emit({values.scalars, {}});
  }

} // namespace tapis::HornICE::qdt
