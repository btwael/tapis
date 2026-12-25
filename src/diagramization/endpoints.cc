//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/diagramization/endpoints.hh"

#include <iostream>
#include <stdexcept>
#include <utility>
#include "tapis/aggregation/endpoint.hh"
#include "tapis/options.hh"

namespace tapis::diagramization {

  namespace tf = termface::core;

  //*-- Endpoints
  Endpoints::Endpoints(const aggregation::Plan &plan, unsigned long width) : _plan(plan), _width(width) {
    if(!width) { throw std::invalid_argument("Expected at least one aggregation endpoint"); }
  }

  void Endpoints::transform(Problem &problem) {
    _endpoints.clear();
    _selected.clear();
    for(auto &[predicate, view]: problem.views()) {
      auto source = view.source ? view.source : predicate;
      auto &context = source->symbol()->context();
      for(std::size_t i = 0; i < source->parameters().size(); ++i) {
        const auto &array = source->parameters()[i];
        auto sort = std::dynamic_pointer_cast<tf::SizedArraySort>(array->sort());
        if(!sort || !sort->element()->is_int()) { continue; }
        const auto &info = source->parameter_info(i);
        if(info.is_shadow && get_options().ice.qdt.abstract_summary_input_arrays) { continue; }
        if(!_plan.selects(aggregation::Term::Kind::sum, info.name) &&
           !_plan.selects(aggregation::Term::Kind::count, info.name)) {
          continue;
        }
        _selected[source].push_back(array);
        for(unsigned long j = 0; j < _width; ++j) {
          auto q = context.fresh_constant("!q", context.Int.sort());
          _endpoints[predicate].push_back({q, array, source->length(i)});
          view.endpoints[array].push_back(q);
          view.dimensions.push_back(q);
          view.buckets.emplace_back(index_bucket);
        }
      }
    }
  }

  z3::expr Endpoints::project(const ice::Datapoint *source, const Predicate *predicate,
                              const ice::DatapointValues &values, const Next &next) const {
    auto found = _endpoints.find(predicate);
    if(found == _endpoints.end()) { return next(predicate, values); }
    auto assigned = values;
    z3::expr_vector labels(source->constant().ctx());
    const auto &endpoints = found->second;
    auto enumerate = [&](auto &self, std::size_t depth) -> void {
      if(depth == endpoints.size()) {
        labels.push_back(next(predicate, assigned));
        return;
      }
      const auto &endpoint = endpoints[depth];
      auto array = std::static_pointer_cast<tf::SizedArrayValue>(values.at(endpoint.array));
      auto &integers = endpoint.variable->context().Int;
      for(std::size_t q = 0; q <= array->size(); ++q) {
        assigned[endpoint.variable] = integers.value(std::to_string(q));
        self(self, depth + 1);
      }
    };
    enumerate(enumerate, 0);
    return labels.size() == 1 ? labels[0] : z3::mk_or(labels);
  }

  void Endpoints::lift(ice::Hypothesis &hypothesis) const {
    for(const auto &[predicate, endpoints]: _endpoints) {
      auto &definition = hypothesis.at(predicate);
      std::vector<std::pair<tf::Expr, tf::Expr>> bindings;
      for(const auto &endpoint: endpoints) { bindings.emplace_back(endpoint.variable, endpoint.length); }
      auto body = aggregation::bind_endpoints(bindings, definition.body());
      definition = ice::LambdaDefinition(predicate, std::move(body), true);
    }
  }

  bool Endpoints::refine(const ice::DatapointSet &sample) {
    // All cuts of a concrete array can already be observed together at
    // width size + 1. Adding further copies would only repeat observations.
    for(auto point: sample.datapoints()) {
      auto found = _selected.find(point->predicate());
      if(found == _selected.end()) { continue; }
      for(const auto &array: found->second) {
        auto value = std::static_pointer_cast<tf::SizedArrayValue>(point->values().at(array));
        if(value->size() < _width) { continue; }
        ++_width;
        if(get_options().output.statistics) { std::cerr << "Aggregation endpoints per array " << _width << '\n'; }
        return true;
      }
    }
    return false;
  }

} // namespace tapis::diagramization
