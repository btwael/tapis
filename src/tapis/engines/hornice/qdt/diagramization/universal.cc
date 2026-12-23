//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/hornice/qdt/diagramization/universal.hh"

#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>
#include "hcvc/program/variable.hh"

namespace tapis::HornICE::qdt {

  //*-- UniversalDiagramization
  UniversalDiagramization::UniversalDiagramization(QuantifierManager &quantifier_manager, bool quantify)
      : _quantifier_manager(quantifier_manager),
        _quantify(quantify) {}

  void UniversalDiagramization::project_view(const hcvc::Predicate *predicate, LearningView &view) const {
    for(auto qi: _quantifier_manager.quantifiers(predicate)) {
      view.dimensions.push_back(qi->quantifier);
      view.buckets.emplace_back(index_quantifier_bucket);
      view.dimensions.push_back(qi->accessor);
      view.buckets.emplace_back(data_bucket);
    }
  }

  void UniversalDiagramization::project(const hcvc::Predicate *predicate, const DatapointValues &source,
                                        const Emit &emit) const {
    const auto &quantifiers = _quantifier_manager.quantifiers(predicate);
    if(quantifiers.empty()) {
      emit(source);
      return;
    }

    std::vector<const hcvc::ArrayLiteral *> arrays;
    for(auto qi: quantifiers) {
      auto array = dynamic_cast<const hcvc::ArrayLiteral *>(source.at(qi->array).get());
      if(!array) {
        throw std::invalid_argument("Diagramization requires concrete array values");
      }
      if(array->values().empty()) {
        return;
      }
      arrays.push_back(array);
    }

    // Refinement may interleave quantifiers from different arrays. Keep an
    // independent lower bound for each array while enumerating assignments.
    DatapointValues values = source;
    std::map<const hcvc::Variable *, std::size_t> lower_bounds;
    auto enumerate = [&](auto &self, std::size_t depth) -> void {
      if(depth == quantifiers.size()) {
        emit(values);
        return;
      }

      auto qi = quantifiers[depth];
      const auto &elements = arrays[depth]->values();
      auto &lower = lower_bounds[qi->array];
      const auto first = lower;
      for(std::size_t index = first; index < elements.size(); ++index) {
        lower = index;
        values[qi->quantifier] = hcvc::IntegerLiteral::get(std::to_string(index), qi->quantifier->type(),
                                                           _quantifier_manager.context());
        values[qi->accessor] = elements[index];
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

}
