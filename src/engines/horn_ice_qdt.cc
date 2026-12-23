//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/horn_ice_qdt.hh"

#include <iostream>
#include "tapis/engines/options.hh"
#include "tapis/engines/hornice/hornice.hh"
#include "tapis/engines/hornice/qdt/learner.hh"
#include "tapis/engines/hornice/qdt/quantifier.hh"
#include "tapis/engines/hornice/qdt/general_qdt/classifier.hh"

namespace tapis {

  //*-- HornICEQDT
  HornICEQDT::HornICEQDT(const Problem &problem)
      : Engine(problem) {}

  HornICEQDT::~HornICEQDT() = default;

  void HornICEQDT::solve() {
    std::set<const Predicate *> predicates;
    for(const auto &predicate: problem().predicates()) {
      predicates.insert(&predicate);
    }
    HornICE::qdt::QuantifierManager quantifier_manager(problem(), get_options().ice.qdt.quantifier_numbers);

    if(get_options().engine == EngineKind::problem_info) {
      HornICE::qdt::print_learning_views(std::cout, quantifier_manager);
      return;
    }

    HornICE::qdt::GeneralQDT::Classifier classifier(predicates, quantifier_manager);

    HornICE::qdt::Learner learner(quantifier_manager, classifier);
    HornICE::HornICE hice(problem(), learner);
    auto res = hice.verify();
    if(res == HornICE::VerifierResponse::SAFE) {
      std::cout << "SAFE\n";
    } else if(res == HornICE::VerifierResponse::UNSAFE) {
      std::cout << "UNSAFE\n";
    } else {
      std::cout << "UNKNOWN\n";
    }
  }

}
