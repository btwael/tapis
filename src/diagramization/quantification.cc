//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/diagramization/quantification.hh"

#include <algorithm>
#include <iostream>
#include <map>
#include <memory>
#include <string>

namespace tapis::diagramization {

  //*-- Quantification
  void Quantification::use_right_prefix(const Predicate *predicate) { _right.insert(predicate); }

  const QuantifierBlock *Quantification::block(const Predicate *predicate) const {
    return _manager.block(_depth, _right.contains(predicate));
  }

  void Quantification::transform(Problem &problem) {
    _sources.clear();
    for(auto &[predicate, view]: problem.views()) {
      auto scope = block(predicate);
      if(!scope) { continue; }
      if(view.source) { _sources.emplace(predicate, view.source); }
      for(auto qi: scope->indices(view.source ? view.source : predicate)) {
        view.dimensions.push_back(qi->quantifier);
        view.buckets.emplace_back(index_quantifier_bucket);
        view.dimensions.push_back(qi->accessor);
        view.buckets.emplace_back(data_bucket);
      }
    }
  }

  z3::expr Quantification::project(const ice::Datapoint *point, const Predicate *predicate,
                                   const ice::DatapointValues &source, const Next &next) const {
    auto scope = block(predicate);
    if(!scope) { return next(predicate, source); }
    auto &context = point->constant().ctx();
    const auto &quantifiers = scope->indices(point->predicate());
    if(quantifiers.empty()) { return next(predicate, source); }

    // Ordering is local to this block and array. An inner witness may
    // precede the outer index, even when both read the same array.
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

    const bool universal = _kind.value_or(scope->kind()) == termface::core::Quantifier::forall;
    if(labels.empty()) { return context.bool_val(universal); }
    if(labels.size() == 1) { return labels[0]; }
    return universal ? z3::mk_and(labels) : z3::mk_or(labels);
  }

  void Quantification::lift(ice::Hypothesis &hypothesis) const {
    for(auto &[predicate, definition]: hypothesis) {
      auto scope = block(predicate);
      if(!scope) { continue; }
      auto it = _sources.find(predicate);
      auto source = it == _sources.end() ? predicate : it->second;
      auto body = _manager.quantify_block(source, definition.body(), scope->indices(source),
                                          _kind.value_or(scope->kind()), !_quantify);
      definition = ice::LambdaDefinition(predicate, std::move(body), _quantify);
    }
  }

  bool Quantification::refine(const ice::DatapointSet &sample) {
    // All blocks grow together. Only the outermost pass triggers replay.
    if(_depth != 0) { return false; }
    // Once each tuple can include every selected cell, extra indices only
    // repeat observations. In particular they cannot reveal an omitted array.
    auto can_grow = [&](const ice::Datapoint *point) {
      if(!_manager.width()) { return _manager.can_quantify(point->predicate()); }
      for(auto qi: _manager.quantifiers(point->predicate())) {
        auto array = std::static_pointer_cast<termface::core::SizedArrayValue>(point->values().at(qi->array));
        if(array->size() > _manager.width()) { return true; }
      }
      return false;
    };
    const auto &points = sample.datapoints();
    if(std::none_of(points.begin(), points.end(), can_grow)) { return false; }
#ifndef NDEBUG
    std::cout << "Number of quantifier variables incremented\n";
#endif
    _manager.increase(1);
    return true;
  }

} // namespace tapis::diagramization
