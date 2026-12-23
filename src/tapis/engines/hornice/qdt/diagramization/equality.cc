//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/hornice/qdt/diagramization/equality.hh"

#include <algorithm>
#include <utility>
#include "hcvc/logic/termface.hh"
#include "hcvc/program/variable.hh"
#include "tapis/analysis/parameter_equalities.hh"

namespace tapis::HornICE::qdt {

  //*-- EqualityDiagramization
  EqualityDiagramization::EqualityDiagramization(const std::map<const hcvc::Predicate *, hcvc::Expr> &invariants) {
    termface::core::Context context;
    for(const auto &[predicate, invariant]: invariants) {
      const auto &parameters = predicate->parameters();
      if(hcvc::is_true(invariant) || hcvc::is_false(invariant) ||
         std::count_if(parameters.begin(), parameters.end(), [](auto p) { return p->type()->is_int(); }) < 2) {
        continue;
      }

      hcvc::Termface encoder(context);
      std::vector<termface::core::Expr> symbols;
      for(auto parameter: parameters) {
        symbols.push_back(encoder.encode(hcvc::VariableConstant::create(parameter, 0, invariant->context())));
      }
      auto classes = analysis::parameter_equalities(symbols, encoder.encode(invariant));
      // Prefer a source scalar to a synthetic array length. Break ties by
      // parameter order, independently of allocation addresses.
      auto representatives = classes;
      for(std::size_t i = 0; i < classes.size(); ++i) {
        auto &representative = representatives[classes[i]];
        if(parameters[representative]->is_shadow() && !parameters[i]->is_shadow()) {
          representative = i;
        }
      }
      for(std::size_t i = 0; i < classes.size(); ++i) {
        auto representative = representatives[classes[i]];
        if(i != representative) {
          _aliases[predicate].emplace(parameters[i], parameters[representative]);
        }
      }
    }
  }

  void EqualityDiagramization::project_view(const hcvc::Predicate *predicate, LearningView &view) const {
    auto found = _aliases.find(predicate);
    if(found == _aliases.end()) {
      return;
    }

    LearningView reduced;
    reduced.aliases = found->second;
    std::map<const hcvc::Variable *, std::size_t> positions;
    for(auto variable: view.dimensions) {
      if(!reduced.aliases.count(variable)) {
        positions.emplace(variable, reduced.dimensions.size());
        reduced.dimensions.push_back(variable);
        reduced.buckets.emplace_back(ordinary_bucket);
      }
    }

    // Reindex private buckets so unrelated classes cannot collide.
    for(std::size_t i = 0; i < view.dimensions.size(); ++i) {
      auto variable = view.dimensions[i];
      auto alias = reduced.aliases.find(variable);
      auto position = positions.at(alias == reduced.aliases.end() ? variable : alias->second);
      auto &role = reduced.buckets.at(position);
      const auto &incoming = view.buckets.at(i);
      if(incoming == ordinary_bucket) {
        continue;
      }
      if(is_mixed_bucket(incoming) || (role != ordinary_bucket && role != incoming)) {
        role = mixed_bucket(position);
      } else {
        role = incoming;
      }
    }
    view = std::move(reduced);
  }

  void EqualityDiagramization::project(const hcvc::Predicate *predicate, const DatapointValues &values,
                                       const Emit &emit) const {
    auto found = _aliases.find(predicate);
    if(found == _aliases.end()) {
      emit(values);
      return;
    }
    DatapointValues reduced;
    for(const auto &[variable, value]: values) {
      if(!found->second.count(variable)) {
        reduced.emplace_hint(reduced.end(), variable, value);
      }
    }
    emit(reduced);
  }

  bool EqualityDiagramization::observe(const DatapointConstraints &constraints) {
    // The teacher restricts clause antecedents. A consequent can still lie
    // outside that space. Restore its predicate's full view and replay the
    // concrete sample instead of identifying distinct points.
    if(_aliases.empty()) {
      return false;
    }
    bool changed = false;
    for(auto constraint: constraints) {
      for(auto point: constraint->datapoints()) {
        auto found = _aliases.find(point->predicate());
        if(found == _aliases.end()) {
          continue;
        }
        const auto &values = point->values();
        auto agrees = [&](const auto &alias) {
          auto left = std::static_pointer_cast<hcvc::IntegerLiteral>(values.at(alias.first));
          auto right = std::static_pointer_cast<hcvc::IntegerLiteral>(values.at(alias.second));
          return left->value() == right->value();
        };
        if(!std::all_of(found->second.begin(), found->second.end(), agrees)) {
          _aliases.erase(found);
          changed = true;
        }
      }
    }
    return changed;
  }

}
