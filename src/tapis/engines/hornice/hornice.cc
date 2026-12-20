//
// Copyright (c) 2022 Wael-Amine Boutglay
//

#include "tapis/engines/hornice/hornice.hh"

#include "tapis/engines/statistics.hh"
#include "tapis/engines/options.hh"
#include "tapis/engines/hornice/qdt/learner.hh"

namespace tapis::HornICE {

  //*-- HornICE
  HornICE::HornICE(hcvc::Module *module, const hcvc::ClauseSet &clauses, Learner &learner)
      : hcvc::Verifier(module),
        _teacher(clauses, learner.datapoint_manager()),
        _learner(learner) {}

  HornICE::~HornICE() = default;

  hcvc::VerifierResponse HornICE::verify() try {
    DatapointConstraints counterexamples;
    while(true) {
      get_statistics().ice.iterations++;
      auto result = _learner.synthesize(counterexamples);
      if(auto failure = std::get_if<LearningFailure>(&result)) {
        return *failure == LearningFailure::inconsistent ? hcvc::VerifierResponse::UNSAFE
                                                         : hcvc::VerifierResponse::UNKNOWN;
      }
      const auto &hypothesis = std::get<Hypothesis>(result);
      counterexamples = _teacher.check(hypothesis);
      if(counterexamples.empty()) {
        if(get_options().print_invs) {
          for(const auto &[predicate, ld]: hypothesis) {
            std::cout << predicate->name() << ": " << ld.body() << std::endl;
          }
        }
        return hcvc::VerifierResponse::SAFE;
      }
    }
  } catch(const SolverUnknown &error) {
    std::cerr << "Classification solver returned unknown (" << error.what() << ")\n";
    return hcvc::VerifierResponse::UNKNOWN;
  }

}
