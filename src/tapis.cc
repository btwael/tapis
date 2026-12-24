//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/tapis.hh"

#include <iostream>
#include <utility>
#include "tapis/ice/teacher/teacher.hh"
#include "tapis/options.hh"
#include "tapis/qdt/learner.hh"
#include "tapis/quantifier.hh"
#include "tapis/statistics.hh"

namespace tapis {

  static VerificationResult learn(ice::Learner &learner, ice::Teacher &teacher) try {
    ice::DatapointConstraints counterexamples;
    while(true) {
      get_statistics().ice.iterations++;
      auto result = learner.synthesize(counterexamples);
      if(auto failure = std::get_if<ice::LearningFailure>(&result)) {
        if(*failure == ice::LearningFailure::inconsistent) return Unsafe{};
        return Unknown{};
      }

      const auto &hypothesis = std::get<ice::Hypothesis>(result);
      auto feedback = teacher.check(hypothesis);
      if(std::holds_alternative<Unknown>(feedback)) return Unknown{};
      if(std::holds_alternative<ice::Valid>(feedback)) {
        Solution solution;
        for(const auto &[predicate, definition]: hypothesis) {
          solution.emplace(predicate->symbol(), definition.body());
        }
        return solution;
      }
      counterexamples = std::get<ice::DatapointConstraints>(std::move(feedback));
      get_statistics().ice.counterexamples += counterexamples.size();
    }
  } catch(const ice::SolverUnknown &error) {
    std::cerr << "Solver returned unknown (" << error.what() << ")\n";
    return Unknown{};
  }

  //*-- Tapis
  VerificationResult Tapis::verify() const {
    QuantifierManager quantifiers(_problem, get_options().ice.qdt.quantifier_numbers);
    qdt::Learner learner(quantifiers);
    ice::Teacher teacher(_problem, learner.datapoint_manager(), learner.initial_value_bound());
    auto result = learn(learner, teacher);
    get_statistics().ice.datapoints = learner.datapoint_manager().size();
    return result;
  }

} // namespace tapis
