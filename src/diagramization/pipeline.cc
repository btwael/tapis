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

  LearningViews Pipeline::project_views(const tapis::Problem &problem) const {
    Problem projected(problem);
    for(const auto &pass: _passes) { pass->transform(projected); }
    return std::move(projected.views());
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
    auto visit = [&](auto &self, std::size_t stage, const Predicate *predicate,
                     const ice::DatapointValues &values) -> z3::expr {
      if(stage == _passes.size()) {
        auto point = _manager.get_datapoint(predicate, values);
        points.push_back(point);
        return point->constant();
      }
      return _passes[stage]->project(source, predicate, values,
                                     [&](const Predicate *target, const ice::DatapointValues &next) {
                                       return self(self, stage + 1, target, next);
                                     });
    };
    auto formula = visit(visit, 0, source->predicate(), source->values());
    return _cache.emplace(source, Projection{std::move(formula), std::move(points)}).first->second;
  }

  const ice::DatapointConstraint *Pipeline::reduce_constraint(const ice::DatapointConstraint *constraint) {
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
    for(auto constraint: constraints) { reduced.push_back(reduce_constraint(constraint)); }
    return reduced;
  }

  void Pipeline::lift(ice::Hypothesis &hypothesis) const {
    for(auto it = _passes.rbegin(); it != _passes.rend(); ++it) { (*it)->lift(hypothesis); }
  }

  bool Pipeline::refine(ice::DatapointSet &sample) {
    // More indices cannot change the truth value of an empty domain.
    // Check these fixed labels together, without committing them to the concrete sample.
    ice::Datapoints positive, negative;
    for(auto point: sample.datapoints()) {
      // One empty branch can fix the entire formula even if its sibling has leaves.
      auto label = project(point).formula.simplify();
      if(label.is_true()) { positive.push_back(point); }
      if(label.is_false()) { negative.push_back(point); }
    }
    if(!positive.empty() || !negative.empty()) {
      auto trial = sample.working_copy();
      if(!trial.force(positive, ice::Classification::positive) ||
         !trial.force(negative, ice::Classification::negative)) {
        return false;
      }
    }

    // Try additional count targets before widening a Cartesian product.
    for(auto pass = _passes.rbegin(); pass != _passes.rend(); ++pass) {
      if((*pass)->refine(sample)) { return true; }
    }
    return false;
  }

  bool Pipeline::prepare(const ice::DatapointSet &sample, const attributes::Attributes &tests) {
    bool changed = false;
    for(auto &pass: _passes) {
      for(auto point: pass->prepare(sample, tests)) { changed |= _cache.erase(point) != 0; }
    }
    return changed;
  }

  void Pipeline::clear() {
    _cache.clear();
    _manager.clear();
  }

} // namespace tapis::diagramization
