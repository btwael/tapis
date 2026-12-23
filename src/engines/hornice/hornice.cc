//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/hornice/hornice.hh"

#include <iostream>
#include "tapis/statistics.hh"

namespace tapis::HornICE {

  //*-- HornICE
  HornICE::HornICE(const Problem &problem, Learner &learner)
      : _teacher(problem, learner.datapoint_manager()), _learner(learner) {}

  VerificationResult HornICE::verify() try {
    DatapointConstraints counterexamples;
    while(true) {
      get_statistics().ice.iterations++;
      auto result = _learner.synthesize(counterexamples);
      if(auto failure = std::get_if<LearningFailure>(&result)) {
        if(*failure == LearningFailure::inconsistent) return Unsafe{};
        return Unknown{};
      }
      const auto &hypothesis = std::get<Hypothesis>(result);
      counterexamples = _teacher.check(hypothesis);
      if(counterexamples.empty()) {
        Solution solution;
        for(const auto &[predicate, definition]: hypothesis) {
          solution.emplace(predicate->symbol(), definition.body());
        }
        return solution;
      }
    }
  } catch(const SolverUnknown &error) {
    std::cerr << "Solver returned unknown (" << error.what() << ")\n";
    return Unknown{};
  }

} // namespace tapis::HornICE
