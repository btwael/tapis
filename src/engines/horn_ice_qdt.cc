//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/horn_ice_qdt.hh"

#include "tapis/options.hh"
#include "tapis/statistics.hh"
#include "tapis/engines/hornice/hornice.hh"
#include "tapis/engines/hornice/qdt/learner.hh"
#include "tapis/engines/hornice/qdt/quantifier.hh"

namespace tapis {

  //*-- HornICEQDT
  HornICEQDT::HornICEQDT(const Problem &problem) : Engine(problem) {}

  HornICEQDT::~HornICEQDT() = default;

  VerificationResult HornICEQDT::solve() {
    HornICE::qdt::QuantifierManager quantifier_manager(problem(), get_options().ice.qdt.quantifier_numbers);
    HornICE::qdt::Learner learner(quantifier_manager);
    HornICE::HornICE hice(problem(), learner, learner.initial_value_bound());
    auto result = hice.verify();
    get_statistics().ice.datapoints = learner.datapoint_manager().size();
    return result;
  }

} // namespace tapis
