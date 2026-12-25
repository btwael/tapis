//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/diagramization/equality.hh"

#include <algorithm>
#include <utility>
#include "tapis/analysis/parameter_equalities.hh"

namespace tapis::diagramization {

  //*-- Equality
  Equality::Equality(const tapis::Problem &problem, const Solution &invariants) {
    for(const auto &declaration: problem.predicates()) {
      auto predicate = &declaration;
      const auto &invariant = invariants.at(predicate->symbol());
      const auto &dimensions = predicate->view().dimensions;
      auto &context = invariant->context();
      if(invariant->sy_equals(context.Bool.True()) || invariant->sy_equals(context.Bool.False())) { continue; }

      auto classes = analysis::parameter_equalities(dimensions, invariant);
      // Prefer a source scalar to size(a) or a synthetic length. Use the
      // initial view order to break ties, including between two array sizes.
      auto source_scalar = [&](std::size_t position) {
        const auto &parameters = predicate->parameters();
        auto it = std::find(parameters.begin(), parameters.end(), dimensions[position]);
        return it != parameters.end() && !predicate->parameter_info(it - parameters.begin()).is_shadow;
      };
      auto representatives = classes;
      for(std::size_t i = 0; i < classes.size(); ++i) {
        auto &representative = representatives[classes[i]];
        if(i != representative && !source_scalar(representative) && source_scalar(i)) { representative = i; }
      }
      for(std::size_t i = 0; i < classes.size(); ++i) {
        auto representative = representatives[classes[i]];
        if(i != representative) { _aliases[predicate].emplace(dimensions[i], dimensions[representative]); }
      }
    }
  }

  void Equality::project_view(const Predicate *predicate, LearningView &view) const {
    auto found = _aliases.find(predicate);
    if(found == _aliases.end()) { return; }

    LearningView reduced;
    reduced.endpoints = std::move(view.endpoints);
    reduced.endpoint_indices = std::move(view.endpoint_indices);
    reduced.aliases = found->second;
    std::map<termface::core::Expr, std::size_t> positions;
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
      if(incoming == ordinary_bucket) { continue; }
      if(is_mixed_bucket(incoming) || (role != ordinary_bucket && role != incoming)) {
        role = mixed_bucket(position);
      } else {
        role = incoming;
      }
    }
    view = std::move(reduced);
  }

  z3::expr Equality::project(const ice::Datapoint *source, const Predicate *predicate,
                             const ice::DatapointValues &values, const Next &next) const {
    auto found = _aliases.find(source->predicate());
    if(found == _aliases.end()) { return next(predicate, values); }
    auto reduced = values;
    for(const auto &[variable, representative]: found->second) { reduced.erase(variable); }
    return next(predicate, reduced);
  }

  bool Equality::observe(const ice::DatapointConstraints &constraints) {
    // The teacher restricts clause antecedents. A consequent can still lie
    // outside that space. Restore its predicate's full view and replay the
    // concrete sample instead of identifying distinct points.
    if(_aliases.empty()) { return false; }
    bool changed = false;
    for(auto constraint: constraints) {
      for(auto point: constraint->datapoints()) {
        auto found = _aliases.find(point->predicate());
        if(found == _aliases.end()) { continue; }
        // Observation precedes diagramization, so size(a) may still be implicit in a.
        const auto &values = point->values();
        auto agrees = [&](const auto &alias) {
          return ice::dimension_value(values, alias.first)->equals(ice::dimension_value(values, alias.second));
        };
        if(!std::all_of(found->second.begin(), found->second.end(), agrees)) {
          _aliases.erase(found);
          changed = true;
        }
      }
    }
    return changed;
  }

} // namespace tapis::diagramization
