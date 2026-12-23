//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/hornice/qdt/diagramization/array_elimination.hh"

#include <utility>
#include "hcvc/program/variable.hh"

namespace tapis::HornICE::qdt {

  //*-- ArrayEliminationDiagramization
  void ArrayEliminationDiagramization::project_view(const hcvc::Predicate *, LearningView &view) const {
    LearningView scalars;
    for(std::size_t i = 0; i < view.dimensions.size(); ++i) {
      if(!view.dimensions[i]->type()->is_array()) {
        scalars.dimensions.push_back(view.dimensions[i]);
        scalars.buckets.push_back(view.buckets.at(i));
      }
    }
    view = std::move(scalars);
  }

  void ArrayEliminationDiagramization::project(const hcvc::Predicate *, const DatapointValues &values,
                                               const Emit &emit) const {
    // HCVC already represents lengths and the sampled array reads as scalars.
    DatapointValues scalars;
    for(const auto &[variable, value]: values) {
      if(!variable->type()->is_array()) {
        scalars.emplace_hint(scalars.end(), variable, value);
      }
    }
    emit(scalars);
  }

}
