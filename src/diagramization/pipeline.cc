//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/diagramization/pipeline.hh"

#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace tapis::diagramization {

  //*-- Pipeline
  Pipeline::Pipeline(z3::context &context) : _manager(context) {}

  void Pipeline::add(std::unique_ptr<Pass> pass) {
    if(!pass || !_cache.empty()) {
      throw std::invalid_argument("Add diagramization passes before projecting datapoints");
    }
    _passes.push_back(std::move(pass));
  }

  LearningViews Pipeline::project_views(const Problem &problem) const {
    LearningViews views;
    for(const auto &predicate: problem.predicates()) {
      const auto &source = predicate.view();
      auto &view = views.try_emplace(&predicate, source.dimensions, source.buckets).first->second;
      for(const auto &pass: _passes) { pass->project_view(&predicate, view); }
    }
    return views;
  }

  bool Pipeline::observe(const ice::DatapointConstraints &constraints) {
    bool changed = false;
    for(auto &pass: _passes) {
      if(pass->observe(constraints)) { changed = true; }
    }
    return changed;
  }

  const ice::Datapoints &Pipeline::projections(const ice::Datapoint *source) {
    if(auto it = _cache.find(source); it != _cache.end()) { return it->second; }

    ice::Datapoints projected;
    auto project = [&](auto &self, std::size_t stage, const ice::DatapointValues &values) -> void {
      if(stage == _passes.size()) {
        projected.push_back(_manager.get_datapoint(source->predicate(), values));
        return;
      }
      _passes[stage]->project(source->predicate(), values,
                              [&](const ice::DatapointValues &next) { self(self, stage + 1, next); });
    };
    project(project, 0, source->values());
    return _cache.emplace(source, std::move(projected)).first->second;
  }

  const ice::DatapointConstraint *Pipeline::reduce(const ice::DatapointConstraint *constraint) {
    auto formula = constraint->formula();
    auto &context = formula.ctx();
    z3::expr_vector from(context), to(context);
    ice::Datapoints projected;
    std::unordered_set<const ice::Datapoint *> seen;
    for(auto source: constraint->datapoints()) {
      z3::expr_vector terms(context);
      for(auto point: projections(source)) {
        terms.push_back(point->constant());
        if(seen.insert(point).second) { projected.push_back(point); }
      }
      from.push_back(source->constant());
      if(terms.empty()) {
        to.push_back(context.bool_val(true));
      } else {
        to.push_back(terms.size() == 1 ? terms[0] : z3::mk_and(terms));
      }
    }
    return _manager.get_constraint(std::move(projected), formula.substitute(from, to));
  }

  ice::DatapointConstraints Pipeline::reduce(const ice::DatapointConstraints &constraints) {
    ice::DatapointConstraints reduced;
    reduced.reserve(constraints.size());
    for(auto constraint: constraints) { reduced.push_back(reduce(constraint)); }
    return reduced;
  }

  void Pipeline::lift(ice::Hypothesis &hypothesis) const {
    for(auto it = _passes.rbegin(); it != _passes.rend(); ++it) {
      for(auto &[predicate, definition]: hypothesis) { definition = (*it)->lift(definition); }
    }
  }

  bool Pipeline::refine(ice::DatapointSet &sample) {
    // The empty conjunction is true for every number of quantified indices.
    ice::Datapoints empty;
    for(auto point: sample.datapoints()) {
      if(projections(point).empty()) { empty.push_back(point); }
    }
    if(!empty.empty() && !sample.sat(empty, ice::Classification::positive)) { return false; }

    for(auto &pass: _passes) {
      if(pass->refine()) { return true; }
    }
    return false;
  }

  void Pipeline::clear() {
    _cache.clear();
    _manager.clear();
  }

} // namespace tapis::diagramization
