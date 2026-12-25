//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/diagramization/lazy.hh"

#include <algorithm>
#include <iostream>
#include <unordered_map>
#include <utility>
#include "signatures.hh"
#include "termface/z3.hh"
#include "tapis/aggregation/endpoint.hh"
#include "tapis/aggregation/evaluator.hh"
#include "tapis/options.hh"

namespace tapis::diagramization {

  namespace tf = termface::core;

  namespace {

    using Bindings = std::unordered_map<tf::Expr, tf::Expr>;
    using Terms = std::vector<tf::Expr>;

    // Array elimination retains all scalar parameters and any explicit
    // lengths. Only points agreeing on them can share an observation.
    bool same_scalars(const ice::Datapoint *left, const ice::Datapoint *right) {
      if(left->predicate() != right->predicate()) { return false; }
      for(const auto &[dimension, value]: left->values()) {
        auto other = right->values().at(dimension);
        if(value->is_array()) { continue; }
        if(value->is_sized_array()) {
          if(std::static_pointer_cast<tf::SizedArrayValue>(value)->size() !=
             std::static_pointer_cast<tf::SizedArrayValue>(other)->size()) {
            return false;
          }
        } else if(!value->equals(other)) {
          return false;
        }
      }
      return true;
    }

    tf::Expr read(const QuantifierInfo &index, const ice::DatapointValues &values) {
      const auto &array = values.at(index.array);
      if(auto native = std::dynamic_pointer_cast<tf::ArrayValue>(array)) { return native->select(index.quantifier); }
      return index.array->context().eval(index.read(), values);
    }

    void collect_columns(const tf::Expr &expression, Terms &columns) {
      auto app = std::dynamic_pointer_cast<tf::AppExpr>(expression);
      if(!app) { return; }
      if(auto term = aggregation::Term::match(expression); term && term->native()) {
        if(std::ranges::find(columns, expression) == columns.end()) { columns.push_back(expression); }
        return;
      }
      for(const auto &argument: app->arguments()) { collect_columns(argument, columns); }
    }

    // Replace each aggregate dimension by its exact value on the saved
    // array. Both interval endpoints and the counted value can depend on
    // the symbolic indices. No uninterpreted function reaches discovery.
    Bindings observations(const std::vector<ArrayFamily> &prefix, const Terms &columns,
                          const ice::DatapointValues &values) {
      Bindings bindings;
      for(const auto &family: prefix) {
        for(auto index: family.indices()) { bindings.emplace(index->accessor, read(*index, values)); }
      }
      std::unordered_map<tf::Expr, aggregation::Evaluator> evaluators;
      auto argument = [&](const tf::Expr &term) {
        if(!term) { return tf::Expr{}; }
        auto it = bindings.find(term);
        if(it != bindings.end()) { return it->second; }
        return term->context().eval(term, values);
      };
      for(const auto &column: columns) {
        auto term = *aggregation::Term::match(column);
        auto &evaluator = evaluators.try_emplace(term.array(), values.at(term.array())).first->second;
        auto lower = argument(term.lower()), upper = argument(term.upper()), target = argument(term.counted_value());
        bindings.emplace(column, evaluator.aggregate(std::move(lower), std::move(upper), std::move(target)));
      }
      return bindings;
    }

    // Distinguish tuples by the set of concrete arrays yielding exactly
    // their observed cells. Sharing a representative of each such set
    // preserves coverage even when the current tests cannot separate it.
    tf::Expr agrees(tf::Context &context, const Bindings &reads, const Bindings &other) {
      Terms equal;
      for(const auto &[dimension, value]: reads) { equal.push_back(context.eq(value, other.at(dimension))); }
      return context.And(std::move(equal));
    }

  } // namespace

  //*-- LazyQuantification
  LazyQuantification::LazyQuantification(QuantifierManager &manager, bool quantify,
                                         const std::vector<const Predicate *> &right)
      : _manager(manager), _solver(std::make_unique<termface::Z3Solver>(manager.context())), _quantify(quantify),
        _right(right.begin(), right.end()) {}

  void LazyQuantification::enable_endpoints(const aggregation::Plan &plan, unsigned long width, bool outer) {
    if(!width) { return; }
    _initial_width = width;
    _outer = outer;
    for(const auto &predicate: _manager.problem().predicates()) {
      for(std::size_t i = 0; i < predicate.parameters().size(); ++i) {
        const auto &array = predicate.parameters()[i];
        auto native = std::dynamic_pointer_cast<tf::ArraySort>(array->sort());
        if(!native || !native->element()->is_int()) { continue; }
        const auto &info = predicate.parameter_info(i);
        if(info.is_shadow && get_options().ice.qdt.abstract_summary_input_arrays) { continue; }
        if(plan.selects(aggregation::Term::Kind::sum, info.name) ||
           plan.selects(aggregation::Term::Kind::count, info.name)) {
          _selected[&predicate].push_back(array);
        }
      }
    }
  }

  void LazyQuantification::transform(Problem &problem) {
    _sources.clear();
    _prefixes.clear();
    _groups.clear();
    _tests.clear();
    _columns.clear();
    for(auto &[predicate, view]: problem.views()) {
      auto source = view.source ? view.source : predicate;
      _sources.emplace(predicate, source);
      _columns.try_emplace(predicate);
      auto &prefix = _prefixes[predicate];
      auto endpoints = [&] {
        auto found = _selected.find(source);
        if(!_endpoint_width || found == _selected.end()) { return; }
        auto &context = _manager.context();
        Terms variables;
        for(const auto &array: found->second) {
          for(unsigned long i = 0; i < _endpoint_width; ++i) {
            auto q = context.fresh_constant("!q", context.Int.sort());
            view.endpoints[array].push_back(q);
            view.dimensions.push_back(q);
            view.buckets.push_back(index_bucket);
            variables.push_back(q);
          }
        }
        prefix.emplace_back(std::move(variables));
      };
      if(_outer) { endpoints(); }
      for(std::size_t depth = 0; depth < _manager.depth(); ++depth) {
        auto block = _manager.block(depth, _right.contains(predicate));
        if(!block || block->indices(source).empty()) { continue; }
        prefix.emplace_back(block->indices(source), block->kind()).extend(view);
      }
      if(!_outer) { endpoints(); }
    }
  }

  ice::Datapoints LazyQuantification::prepare(const ice::DatapointSet &sample, const attributes::Attributes &tests) {
    ice::Datapoints changed;
    for(const auto &[predicate, attributes]: tests) {
      auto &active = _tests[predicate];
      if(std::ranges::equal(active, attributes,
                            [](const auto &term, auto test) { return term == test->constraint(); })) {
        continue;
      }
      active.clear();
      auto &columns = _columns.at(predicate);
      columns.clear();
      for(auto test: attributes) {
        active.push_back(test->constraint());
        collect_columns(test->constraint(), columns);
      }
      for(auto &[point, group]: _groups) {
        if(point->predicate() == _sources.at(predicate)) {
          changed.push_back(point);
          group->representatives.erase(predicate);
        }
      }
    }
    for(auto point: sample.datapoints()) {
      if(_groups.contains(point)) { continue; }
      std::shared_ptr<Group> group;
      for(const auto &[previous, existing]: _groups) {
        if(previous == existing->peers.front() && same_scalars(point, previous)) {
          group = existing;
          break;
        }
      }
      if(!group) { group = std::make_shared<Group>(); }
      changed.insert(changed.end(), group->peers.begin(), group->peers.end());
      group->representatives.clear();
      group->peers.push_back(point);
      _groups.emplace(point, std::move(group));
    }
    return changed;
  }

  z3::expr LazyQuantification::project(const ice::Datapoint *source, const Predicate *predicate,
                                       const ice::DatapointValues &values, const Next &next) const try {
    const auto &prefix = _prefixes.at(predicate);
    if(prefix.empty()) { return next(predicate, values); }
    auto &context = _manager.context();
    const auto &columns = _columns.at(predicate);
    auto reads = observations(prefix, columns, values);
    Terms tests;
    for(const auto &test: _tests.at(predicate)) {
      auto term = context.substitute_free_constants(test, reads);
      tests.push_back(context.eval(std::move(term), values));
    }

    auto &group = *_groups.at(source);
    const auto &peers = group.peers;
    if(peers.size() > 1) {
      for(auto peer: peers) {
        tests.push_back(peer == source ? context.Bool.True()
                                       : agrees(context, reads, observations(prefix, columns, peer->values())));
      }
    }

    SignatureDiscovery discovery(*_solver, prefix, values);
    return discovery.classify(source->constant().ctx(), tests, [&](const Signature &signature, const tf::Model &model) {
      auto materialize = [&] {
        ice::DatapointValues tuple;
        for(const auto &family: prefix) {
          for(const auto &q: family.endpoints()) { tuple.emplace(q, model->eval(q)); }
          for(auto index: family.indices()) {
            tuple.emplace(index->quantifier, model->eval(index->quantifier));
            tuple.emplace(index->accessor, model->eval(reads.at(index->accessor)));
          }
        }
        return tuple;
      };

      auto assigned = values;
      if(peers.size() > 1) {
        auto &tuple = group.representatives[predicate][signature];
        if(tuple.empty()) { tuple = materialize(); }
        assigned.insert(tuple.begin(), tuple.end());
      } else {
        auto tuple = materialize();
        assigned.insert(tuple.begin(), tuple.end());
      }
      return next(predicate, assigned);
    });
  } catch(const tf::ModelEvaluationError &error) { throw ice::SolverUnknown(error.what()); }

  void LazyQuantification::lift(ice::Hypothesis &hypothesis) const {
    for(auto &[predicate, definition]: hypothesis) {
      const auto &prefix = _prefixes.at(predicate);
      auto source = _sources.at(predicate);
      auto body = definition.body();
      for(auto it = prefix.rbegin(); it != prefix.rend(); ++it) {
        if(it->endpoints().empty()) {
          body = _manager.quantify_block(source, body, it->indices(), it->kind(), !_quantify);
        } else {
          std::vector<std::pair<tf::Expr, tf::Expr>> endpoints;
          for(const auto &q: it->endpoints()) { endpoints.emplace_back(q, nullptr); }
          body = aggregation::bind_endpoints(endpoints, std::move(body));
        }
      }
      definition = ice::LambdaDefinition(predicate, std::move(body));
    }
  }

  bool LazyQuantification::refine(const ice::DatapointSet &sample) {
    // First exhaust ranges derived directly from the program. A new
    // symbolic cut can expose another distinction between scalar peers.
    for(auto point: sample.datapoints()) {
      if(!_selected.contains(point->predicate())) { continue; }
      if(_endpoint_width && _groups.at(point)->peers.size() <= _endpoint_width) { continue; }
      _endpoint_width = _endpoint_width ? _endpoint_width + 1 : _initial_width;
      if(get_options().output.statistics) {
        std::cerr << "Aggregation endpoints per array " << _endpoint_width << '\n';
      }
      return true;
    }
    // At most one distinguishing index per other tuple is enough to
    // separate a point from every distinguishable peer simultaneously.
    for(auto point: sample.datapoints()) {
      if(!_manager.can_quantify(point->predicate())) { continue; }
      if(_manager.width() && _groups.at(point)->peers.size() <= _manager.width() + 1) { continue; }
      _manager.increase(1);
      if(get_options().output.statistics) { std::cerr << "Indices per array " << _manager.width() << '\n'; }
      return true;
    }
    return false;
  }

} // namespace tapis::diagramization
