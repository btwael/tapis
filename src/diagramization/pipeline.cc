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

  const Pipeline::Projection &Pipeline::project(const ice::Datapoint *source) {
    if(auto it = _cache.find(source); it != _cache.end()) { return it->second; }

    ice::Datapoints points;
    auto visit = [&](auto &self, std::size_t stage, const ice::DatapointValues &values) -> z3::expr {
      if(stage == _passes.size()) {
        auto point = _manager.get_datapoint(source->predicate(), values);
        points.push_back(point);
        return point->constant();
      }
      return _passes[stage]->project(source->constant().ctx(), source->predicate(), values,
                                     [&](const ice::DatapointValues &next) { return self(self, stage + 1, next); });
    };
    auto formula = visit(visit, 0, source->values());
    return _cache.emplace(source, Projection{std::move(formula), std::move(points)}).first->second;
  }

  const ice::DatapointConstraint *Pipeline::reduce(const ice::DatapointConstraint *constraint) {
    auto formula = constraint->formula();
    auto &context = formula.ctx();
    z3::expr_vector from(context), to(context);
    ice::Datapoints projected;
    std::unordered_set<const ice::Datapoint *> seen;
    for(auto source: constraint->datapoints()) {
      const auto &projection = project(source);
      from.push_back(source->constant());
      to.push_back(projection.formula);
      for(auto point: projection.points) {
        if(seen.insert(point).second) { projected.push_back(point); }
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
    // More indices cannot change the truth value of an empty domain.
    // Check these fixed labels together, without committing them to the concrete sample.
    ice::Datapoints positive, negative;
    for(auto point: sample.datapoints()) {
      const auto &projection = project(point);
      if(!projection.points.empty()) { continue; }
      (projection.formula.is_true() ? positive : negative).push_back(point);
    }
    if(!positive.empty() || !negative.empty()) {
      auto trial = sample.working_copy();
      if(!trial.force(positive, ice::Classification::positive) ||
         !trial.force(negative, ice::Classification::negative)) {
        return false;
      }
    }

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
