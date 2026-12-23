//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/hornice/qdt/diagram.hh"

#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace tapis::HornICE::qdt {

  //*-- Diagramization
  LambdaDefinition Diagramization::lift(const LambdaDefinition &definition) const {
    return definition;
  }

  bool Diagramization::observe(const DatapointConstraints &) {
    return false;
  }

  bool Diagramization::refine() {
    return false;
  }

  //*-- DiagramPipeline
  DiagramPipeline::DiagramPipeline(z3::context &context)
      : _manager(context) {}

  void DiagramPipeline::add(std::unique_ptr<Diagramization> pass) {
    if(!pass || !_cache.empty()) {
      throw std::invalid_argument("Add diagramization passes before projecting datapoints");
    }
    _passes.push_back(std::move(pass));
  }

  LearningViews DiagramPipeline::project_views(const ParameterBuckets &buckets) const {
    LearningViews views;
    for(const auto &[predicate, roles]: buckets) {
      const auto &parameters = predicate->parameters();
      if(parameters.size() != roles.size()) {
        throw std::invalid_argument("Expected one bucket per predicate parameter");
      }
      auto &view = views[predicate];
      view.dimensions.assign(parameters.begin(), parameters.end());
      view.buckets = roles;
      for(const auto &pass: _passes) {
        pass->project_view(predicate, view);
      }
    }
    return views;
  }

  bool DiagramPipeline::observe(const DatapointConstraints &constraints) {
    bool changed = false;
    for(auto &pass: _passes) {
      if(pass->observe(constraints)) {
        changed = true;
      }
    }
    return changed;
  }

  const Datapoints &DiagramPipeline::get_diagrams(const Datapoint *source) {
    if(auto it = _cache.find(source); it != _cache.end()) {
      return it->second;
    }

    Datapoints diagrams;
    auto project = [&](auto &self, std::size_t stage, const DatapointValues &values) -> void {
      if(stage == _passes.size()) {
        diagrams.push_back(_manager.get_datapoint(source->predicate(), values));
        return;
      }
      _passes[stage]->project(source->predicate(), values, [&](const DatapointValues &next) {
        self(self, stage + 1, next);
      });
    };
    project(project, 0, source->values());
    return _cache.emplace(source, std::move(diagrams)).first->second;
  }

  const DatapointConstraint *DiagramPipeline::reduce(const DatapointConstraint *constraint) {
    auto formula = constraint->formula();
    auto &context = formula.ctx();
    z3::expr_vector from(context), to(context);
    Datapoints projected;
    std::unordered_set<const Datapoint *> seen;
    for(auto source: constraint->datapoints()) {
      z3::expr_vector terms(context);
      for(auto diagram: get_diagrams(source)) {
        terms.push_back(diagram->constant());
        if(seen.insert(diagram).second) {
          projected.push_back(diagram);
        }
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

  DatapointConstraints DiagramPipeline::reduce(const DatapointConstraints &constraints) {
    DatapointConstraints reduced;
    reduced.reserve(constraints.size());
    for(auto constraint: constraints) {
      reduced.push_back(reduce(constraint));
    }
    return reduced;
  }

  void DiagramPipeline::lift(Hypothesis &hypothesis) const {
    for(auto it = _passes.rbegin(); it != _passes.rend(); ++it) {
      for(auto &[predicate, definition]: hypothesis) {
        definition = (*it)->lift(definition);
      }
    }
  }

  bool DiagramPipeline::refine(DatapointSet &sample) {
    // The empty conjunction is true for every number of quantified indices.
    Datapoints empty;
    for(auto point: sample.datapoints()) {
      if(get_diagrams(point).empty()) {
        empty.push_back(point);
      }
    }
    if(!empty.empty() && !sample.sat(empty, Classification::positive)) {
      return false;
    }

    for(auto &pass: _passes) {
      if(pass->refine()) {
        return true;
      }
    }
    return false;
  }

  void DiagramPipeline::clear() {
    _cache.clear();
    _manager.clear();
  }

}
