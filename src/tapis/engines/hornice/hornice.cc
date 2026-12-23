//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/hornice/hornice.hh"

#include <iostream>
#include "tapis/engines/statistics.hh"
#include "tapis/engines/options.hh"
#include "tapis/engines/hornice/qdt/learner.hh"

namespace tapis::HornICE {

  //*-- HornICE
  HornICE::HornICE(const Problem &problem, Learner &learner)
      : _teacher(problem, learner.datapoint_manager()),
        _learner(learner) {}

  VerifierResponse HornICE::verify() try {
    DatapointConstraints counterexamples;
    while(true) {
      get_statistics().ice.iterations++;
      auto result = _learner.synthesize(counterexamples);
      if(auto failure = std::get_if<LearningFailure>(&result)) {
        return *failure == LearningFailure::inconsistent ? VerifierResponse::UNSAFE
                                                         : VerifierResponse::UNKNOWN;
      }
      const auto &hypothesis = std::get<Hypothesis>(result);
      counterexamples = _teacher.check(hypothesis);
      if(counterexamples.empty()) {
        if(get_options().print_invs) {
          for(const auto &[predicate, ld]: hypothesis) {
            std::cout << predicate->name() << ": " << ld.body()->context().to_string(ld.body()) << std::endl;
          }
        }
        return VerifierResponse::SAFE;
      }
    }
  } catch(const SolverUnknown &error) {
    std::cerr << "Solver returned unknown (" << error.what() << ")\n";
    return VerifierResponse::UNKNOWN;
  }

}
