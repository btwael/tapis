//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/diagramization/quantification.hh"

#include <iostream>
#include <map>
#include <memory>
#include <string>

namespace tapis::diagramization {

  //*-- Quantification
  void Quantification::set_kind(const Predicate *predicate, termface::core::Quantifier kind) {
    _kinds.insert_or_assign(predicate, kind);
  }

  termface::core::Quantifier Quantification::kind(const Predicate *predicate) const {
    auto it = _kinds.find(predicate);
    return it == _kinds.end() ? _kind : it->second;
  }

  void Quantification::transform(Problem &problem) {
    _sources.clear();
    for(auto &[predicate, view]: problem.views()) {
      if(view.source) { _sources.emplace(predicate, view.source); }
      for(auto qi: _manager.quantifiers(view.source ? view.source : predicate)) {
        view.dimensions.push_back(qi->quantifier);
        view.buckets.emplace_back(index_quantifier_bucket);
        view.dimensions.push_back(qi->accessor);
        view.buckets.emplace_back(data_bucket);
      }
    }
  }

  z3::expr Quantification::project(const ice::Datapoint *point, const Predicate *predicate,
                                   const ice::DatapointValues &source, const Next &next) const {
    auto &context = point->constant().ctx();
    const auto &quantifiers = _manager.quantifiers(point->predicate());
    if(quantifiers.empty()) { return next(predicate, source); }

    // Refinement may interleave quantifiers from different arrays. Keep an
    // independent lower bound for each array while enumerating assignments.
    z3::expr_vector labels(context);
    ice::DatapointValues values = source;
    std::map<termface::core::Expr, std::size_t> lower_bounds;
    auto enumerate = [&](auto &self, std::size_t depth) -> void {
      if(depth == quantifiers.size()) {
        labels.push_back(next(predicate, values));
        return;
      }

      auto qi = quantifiers[depth];
      auto array = std::static_pointer_cast<termface::core::SizedArrayValue>(source.at(qi->array));
      auto &lower = lower_bounds[qi->array];
      const auto first = lower;
      for(std::size_t index = first; index < array->size(); ++index) {
        lower = index;
        values[qi->quantifier] = _manager.context().Int.value(std::to_string(index));
        values[qi->accessor] = array->elements()[index];
        self(self, depth + 1);
      }
      lower = first;
    };
    enumerate(enumerate, 0);

    const bool universal = kind(predicate) == termface::core::Quantifier::forall;
    if(labels.empty()) { return context.bool_val(universal); }
    if(labels.size() == 1) { return labels[0]; }
    return universal ? z3::mk_and(labels) : z3::mk_or(labels);
  }

  void Quantification::lift(ice::Hypothesis &hypothesis) const {
    for(auto &[predicate, definition]: hypothesis) {
      auto it = _sources.find(predicate);
      auto source = it == _sources.end() ? predicate : it->second;
      auto body = _manager.quantify(source, definition.body(), kind(predicate), !_quantify);
      definition = ice::LambdaDefinition(predicate, std::move(body), _quantify);
    }
  }

  bool Quantification::refine() {
#ifndef NDEBUG
    std::cout << "Number of quantifier variables incremented\n";
#endif
    _manager.increase(1);
    return true;
  }

} // namespace tapis::diagramization
