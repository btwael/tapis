//
// Copyright (c) 2022 Wael-Amine Boutglay
//

#pragma once

#include <variant>
#include "tapis/engines/hornice/teacher.hh"

namespace tapis::HornICE {

  enum class LearningFailure { inconsistent, insufficient };
  using LearningResult = std::variant<Hypothesis, LearningFailure>;

  class Learner {
  public:
    Learner();
    virtual ~Learner();

    DatapointManager &datapoint_manager() { return _datapoints; }
    virtual LearningResult synthesize(const DatapointConstraints &counterexamples) = 0;

  protected:
    z3::context _context;

  private:
    DatapointManager _datapoints;
  };

}
