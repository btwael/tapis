//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/qdt/learner.hh"

#include <algorithm>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include "tapis/diagramization/aggregation.hh"
#include "tapis/diagramization/array_elimination.hh"
#include "tapis/diagramization/composition.hh"
#include "tapis/diagramization/endpoints.hh"
#include "tapis/diagramization/equality.hh"
#include "tapis/diagramization/lazy.hh"
#include "tapis/diagramization/quantification.hh"
#include "tapis/options.hh"

namespace tapis::qdt {

  static bool lazy_discovery(const QuantifierManager &manager) {
    const auto &qdt = get_options().ice.qdt;
    return manager.has_native_arrays() && (manager.depth() || (qdt.aggregators && !qdt.aggregation.empty()));
  }

  static LearningViews configure(diagramization::Pipeline &pipeline, QuantifierManager &manager, bool quantify) {
    using Connective = QuantificationPlan::Connective;
    std::vector<const Predicate *> right;
    if(manager.connective() != Connective::none) {
      std::unique_ptr<diagramization::Composition> composition;
      if(manager.connective() == Connective::conjunction) {
        composition = std::make_unique<diagramization::Conjoin>();
      } else {
        composition = std::make_unique<diagramization::Disjoin>();
      }
      for(const auto &predicate: manager.problem().predicates()) {
        if(manager.can_quantify(&predicate)) { right.push_back(&composition->split(&predicate).second); }
      }
      pipeline.add(std::move(composition));
    }

    const auto &qdt = get_options().ice.qdt;
    auto endpoints = [&] {
      if(qdt.aggregators && !qdt.aggregation.empty()) {
        pipeline.add(std::make_unique<diagramization::Endpoints>(qdt.aggregation, qdt.aggregators));
      }
    };
    if(qdt.outer_aggregation) { endpoints(); }
    if(lazy_discovery(manager)) {
      auto stage = std::make_unique<diagramization::LazyQuantification>(manager, quantify, right);
      if(qdt.aggregators && !qdt.aggregation.empty()) {
        stage->enable_endpoints(qdt.aggregation, qdt.aggregators, qdt.outer_aggregation);
      }
      pipeline.add(std::move(stage));
    } else {
      for(std::size_t depth = 0; depth < manager.depth(); ++depth) {
        auto stage = std::make_unique<diagramization::Quantification>(manager, depth, quantify);
        for(auto predicate: right) { stage->use_right_prefix(predicate); }
        pipeline.add(std::move(stage));
      }
    }
    if(!qdt.outer_aggregation) { endpoints(); }
    if(!qdt.aggregation.empty()) {
      pipeline.add(std::make_unique<diagramization::Aggregation>(manager.problem(), qdt.aggregation));
    }
    pipeline.add(std::make_unique<diagramization::ArrayElimination>());
    const auto &analysis = manager.problem().preanalysis();
    if(get_options().ice.qdt.eliminate_equalities && analysis && analysis->certified && analysis->strengthened) {
      pipeline.add(std::make_unique<diagramization::Equality>(manager.problem(), analysis->invariants));
    }
    return pipeline.project_views(manager.problem());
  }

  static std::string dimension_name(const Predicate &predicate, const termface::core::Expr &dimension) {
    for(std::size_t i = 0; i < predicate.parameters().size(); ++i) {
      const auto &name = predicate.parameter_info(i).name;
      if(!name.empty()) {
        if(dimension == predicate.parameters()[i]) { return name; }
        if(dimension == predicate.length(i)) { return "size(" + name + ")"; }
      }
    }
    return dimension->context().to_string(dimension);
  }

  //*-- print_learning_views()
  void print_learning_views(std::ostream &out, QuantifierManager &manager) {
    z3::context context;
    diagramization::Pipeline pipeline(context);
    auto views = configure(pipeline, manager, true);
    std::vector<const Predicate *> predicates;
    for(const auto &[predicate, view]: views) { predicates.push_back(predicate); }
    std::sort(predicates.begin(), predicates.end(), [](auto a, auto b) { return a->name() < b->name(); });
    for(auto predicate: predicates) {
      const auto &view = views.at(predicate);
      auto dimensions = view.dimensions.size();
      out << "Dimensions " << predicate->name() << ": " << dimensions + view.aliases.size() << " -> " << dimensions;
      if(!view.endpoints.empty()) { out << " [endpoints per array = " << view.endpoints.begin()->second.size() << ']'; }
      for(const auto &dimension: predicate->view().dimensions) {
        if(auto alias = view.aliases.find(dimension); alias != view.aliases.end()) {
          out << " [" << dimension_name(*predicate, dimension) << " = " << dimension_name(*predicate, alias->second)
              << ']';
        }
      }
      out << '\n';
    }
  }

  //*-- Learner
  Learner::Learner(QuantifierManager &quantifier_manager, bool quantify)
      : _problem(quantifier_manager.problem()), _concrete_sample(_context), _diagramization(_context),
        _lazy(lazy_discovery(quantifier_manager)),
        _attributes(quantifier_manager, configure(_diagramization, quantifier_manager, quantify)),
        _decision_tree(_context, _attributes) {}

  void Learner::reset_projection() {
    // Both the sample and cached attribute evaluations refer to projected datapoints
    // owned by the pipeline. Release those references before clearing it.
    _decision_tree.reset();
    _attributes.reset(_diagramization.project_views(_problem));
    _diagramization.clear();
  }

  bool Learner::replay() {
    _decision_tree.reset();
    _diagramization.clear();
    _diagramization.prepare(_concrete_sample, _attributes.attributes());
    return _decision_tree.add_constraints(_diagramization.reduce(_concrete_sample.constraints()));
  }

  ice::LearningResult Learner::synthesize(const ice::DatapointConstraints &counterexamples) {
    // Only a contradiction in the concrete sample establishes unsafety.
    if(!_concrete_sample.add_constraints(counterexamples)) { return ice::LearningFailure::inconsistent; }

    auto pending = &counterexamples;
    if(_diagramization.observe(counterexamples)) {
      reset_projection();
      pending = &_concrete_sample.constraints();
    }
    while(true) {
      if(_lazy && _diagramization.prepare(_concrete_sample, _attributes.attributes())) {
        _decision_tree.reset();
        pending = &_concrete_sample.constraints();
      }
      if(_decision_tree.add_constraints(_diagramization.reduce(*pending))) {
#ifndef NDEBUG
        std::cout << "Datapoints: " << _concrete_sample.datapoints().size()
                  << " - Diagrams: " << _decision_tree.sample().datapoints().size() << "\n";
#endif
        if(auto hypothesis = _lazy ? _decision_tree.learn([&] { return replay(); }) : _decision_tree.learn()) {
          _diagramization.lift(*hypothesis);
#ifndef NDEBUG
          for(const auto &[predicate, definition]: *hypothesis) {
            std::cout << "    -" << predicate->name() << ": "
                      << definition.body()->context().to_string(definition.body()) << "\n";
          }
#endif
          return std::move(*hypothesis);
        }
        // Even distinct diagrams can still have identical test signatures.
        const auto &options = get_options().ice.qdt;
        if(!_lazy && (!options.aggregators || options.aggregation.empty())) {
          return ice::LearningFailure::insufficient;
        }
      }
      if(!_diagramization.refine(_concrete_sample)) { return ice::LearningFailure::insufficient; }
      reset_projection();
      pending = &_concrete_sample.constraints();
    }
  }

} // namespace tapis::qdt
