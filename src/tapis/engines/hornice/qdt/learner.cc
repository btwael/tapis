//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/hornice/qdt/learner.hh"

#include <algorithm>
#include <iostream>
#include <memory>
#include <utility>
#include "tapis/engines/hornice/qdt/diagramization/array_elimination.hh"
#include "tapis/engines/hornice/qdt/diagramization/equality.hh"
#include "tapis/engines/hornice/qdt/diagramization/universal.hh"
#include "tapis/engines/options.hh"

namespace tapis::HornICE::qdt {

  static void configure(DiagramPipeline &pipeline, QuantifierManager &manager, bool quantify) {
    pipeline.add(std::make_unique<UniversalDiagramization>(manager, quantify));
    pipeline.add(std::make_unique<ArrayEliminationDiagramization>());
    const auto &analysis = manager.problem().preanalysis();
    if(get_options().ice.qdt.eliminate_equalities && analysis && analysis->converged) {
      pipeline.add(std::make_unique<EqualityDiagramization>(manager.problem(), analysis->invariants));
    }
  }

  //*-- print_learning_views()
  void print_learning_views(std::ostream &out, QuantifierManager &manager) {
    z3::context context;
    DiagramPipeline pipeline(context);
    configure(pipeline, manager, true);
    auto views = pipeline.project_views(manager.problem());
    std::vector<const Predicate *> predicates;
    for(const auto &[predicate, view]: views) {
      predicates.push_back(predicate);
    }
    std::sort(predicates.begin(), predicates.end(), [](auto a, auto b) { return a->name() < b->name(); });
    for(auto predicate: predicates) {
      const auto &view = views.at(predicate);
      auto dimensions = view.dimensions.size();
      out << "Dimensions " << predicate->name() << ": " << dimensions + view.aliases.size() << " -> " << dimensions;
      const auto &parameters = predicate->parameters();
      for(std::size_t i = 0; i < parameters.size(); ++i) {
        if(auto alias = view.aliases.find(parameters[i]); alias != view.aliases.end()) {
          auto j = std::find(parameters.begin(), parameters.end(), alias->second) - parameters.begin();
          out << " [" << predicate->parameter_info(i).name << " = " << predicate->parameter_info(j).name << ']';
        }
      }
      out << '\n';
    }
  }

  //*-- Learner
  Learner::Learner(QuantifierManager &quantifier_manager, Classifier &classifier, bool quantify)
      : _problem(quantifier_manager.problem()),
        _source_set(_context),
        _diagramization(_context),
        _decision_tree(classifier, _context) {
    configure(_diagramization, quantifier_manager, quantify);
    reset_diagrams();
  }

  void Learner::reset_diagrams() {
    // Drop attribute evaluations before the diagrams they reference.
    _decision_tree.reset(_diagramization.project_views(_problem));
    _diagramization.clear();
  }

  LearningResult Learner::synthesize(const DatapointConstraints &counterexamples) {
    // Only a contradiction in the concrete sample establishes unsafety.
    if(!_source_set.add_constraints(counterexamples)) {
      return LearningFailure::inconsistent;
    }

    auto pending = &counterexamples;
    if(_diagramization.observe(counterexamples)) {
      reset_diagrams();
      pending = &_source_set.constraints();
    }
    while(!_decision_tree.add_constraints(_diagramization.reduce(*pending))) {
      if(!_diagramization.refine(_source_set)) {
        return LearningFailure::insufficient;
      }

      reset_diagrams();
      pending = &_source_set.constraints();
    }

#ifndef NDEBUG
    std::cout << "Datapoints: " << _source_set.datapoints().size() << " - Diagrams: "
              << _decision_tree.sample().datapoints().size() << "\n";
#endif
    auto hypothesis = _decision_tree.learn();
    if(!hypothesis) {
      return LearningFailure::insufficient;
    }

    _diagramization.lift(*hypothesis);
#ifndef NDEBUG
    for(const auto &[predicate, definition]: *hypothesis) {
      std::cout << "    -" << predicate->name() << ": " << definition.body()->context().to_string(definition.body()) << "\n";
    }
#endif
    return std::move(*hypothesis);
  }

}
