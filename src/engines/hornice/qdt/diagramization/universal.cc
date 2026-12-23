//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/hornice/qdt/diagramization/universal.hh"

#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace tapis::HornICE::qdt {

  //*-- UniversalDiagramization
  UniversalDiagramization::UniversalDiagramization(QuantifierManager &quantifier_manager, bool quantify)
      : _quantifier_manager(quantifier_manager), _quantify(quantify) {}

  void UniversalDiagramization::project_view(const Predicate *predicate, LearningView &view) const {
    for(auto qi: _quantifier_manager.quantifiers(predicate)) {
      view.dimensions.push_back(qi->quantifier);
      view.buckets.emplace_back(index_quantifier_bucket);
      view.dimensions.push_back(qi->accessor);
      view.buckets.emplace_back(data_bucket);
    }
  }

  void UniversalDiagramization::project(const Predicate *predicate, const DatapointValues &source,
                                        const Emit &emit) const {
    const auto &quantifiers = _quantifier_manager.quantifiers(predicate);
    if(quantifiers.empty()) {
      emit(source);
      return;
    }

    // Refinement may interleave quantifiers from different arrays. Keep an
    // independent lower bound for each array while enumerating assignments.
    DatapointValues values = source;
    std::map<termface::core::Expr, std::size_t> lower_bounds;
    auto enumerate = [&](auto &self, std::size_t depth) -> void {
      if(depth == quantifiers.size()) {
        emit(values);
        return;
      }

      auto qi = quantifiers[depth];
      auto array = std::static_pointer_cast<termface::core::SizedArrayValue>(source.at(qi->array));
      auto &lower = lower_bounds[qi->array];
      const auto first = lower;
      for(std::size_t index = first; index < array->size(); ++index) {
        lower = index;
        values[qi->quantifier] = _quantifier_manager.context().Int.value(std::to_string(index));
        values[qi->accessor] = array->elements()[index];
        self(self, depth + 1);
      }
      lower = first;
    };
    enumerate(enumerate, 0);
  }

  LambdaDefinition UniversalDiagramization::lift(const LambdaDefinition &definition) const {
    auto predicate = definition.predicate();
    auto body = _quantifier_manager.quantify(predicate, definition.body(), !_quantify);
    return LambdaDefinition(predicate, body, _quantify);
  }

  bool UniversalDiagramization::refine() {
#ifndef NDEBUG
    std::cout << "Number of quantifier variables incremented\n";
#endif
    _quantifier_manager.increase(1);
    return true;
  }

} // namespace tapis::HornICE::qdt
