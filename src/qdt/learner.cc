//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/qdt/learner.hh"

#include <algorithm>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include "tapis/diagramization/array_elimination.hh"
#include "tapis/diagramization/composition.hh"
#include "tapis/diagramization/equality.hh"
#include "tapis/diagramization/existential.hh"
#include "tapis/diagramization/universal.hh"
#include "tapis/options.hh"

namespace tapis::qdt {

  static LearningViews configure(diagramization::Pipeline &pipeline, QuantifierManager &manager, bool quantify) {
    using Kind = termface::core::Quantifier;
    auto mode = get_options().ice.qdt.quantification;
    if(mode == QuantificationMode::forall) {
      pipeline.add(std::make_unique<diagramization::Universal>(manager, quantify));
    } else if(mode == QuantificationMode::exists) {
      pipeline.add(std::make_unique<diagramization::Existential>(manager, quantify));
    } else {
      std::unique_ptr<diagramization::Composition> composition;
      if(mode == QuantificationMode::conjunction) {
        composition = std::make_unique<diagramization::Conjoin>();
      } else {
        composition = std::make_unique<diagramization::Disjoin>();
      }
      auto quantification = std::make_unique<diagramization::Quantification>(manager, Kind::forall, quantify);
      for(const auto &predicate: manager.problem().predicates()) {
        if(!manager.can_quantify(&predicate)) { continue; }
        const auto &branches = composition->split(&predicate);
        quantification->set_kind(&branches.second, Kind::exists);
      }
      pipeline.add(std::move(composition));
      pipeline.add(std::move(quantification));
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
        _attributes(quantifier_manager, configure(_diagramization, quantifier_manager, quantify)),
        _decision_tree(_context, _attributes) {}

  void Learner::reset_projection() {
    // Both the sample and cached attribute evaluations refer to projected datapoints
    // owned by the pipeline. Release those references before clearing it.
    _decision_tree.reset();
    _attributes.reset(_diagramization.project_views(_problem));
    _diagramization.clear();
  }

  ice::LearningResult Learner::synthesize(const ice::DatapointConstraints &counterexamples) {
    // Only a contradiction in the concrete sample establishes unsafety.
    if(!_concrete_sample.add_constraints(counterexamples)) { return ice::LearningFailure::inconsistent; }

    auto pending = &counterexamples;
    if(_diagramization.observe(counterexamples)) {
      reset_projection();
      pending = &_concrete_sample.constraints();
    }
    while(!_decision_tree.add_constraints(_diagramization.reduce(*pending))) {
      if(!_diagramization.refine(_concrete_sample)) { return ice::LearningFailure::insufficient; }

      reset_projection();
      pending = &_concrete_sample.constraints();
    }

#ifndef NDEBUG
    std::cout << "Datapoints: " << _concrete_sample.datapoints().size()
              << " - Diagrams: " << _decision_tree.sample().datapoints().size() << "\n";
#endif
    auto hypothesis = _decision_tree.learn();
    if(!hypothesis) { return ice::LearningFailure::insufficient; }

    _diagramization.lift(*hypothesis);
#ifndef NDEBUG
    for(const auto &[predicate, definition]: *hypothesis) {
      std::cout << "    -" << predicate->name() << ": " << definition.body()->context().to_string(definition.body())
                << "\n";
    }
#endif
    return std::move(*hypothesis);
  }

} // namespace tapis::qdt
