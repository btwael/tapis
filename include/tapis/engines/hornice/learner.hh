//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <variant>
#include "tapis/engines/hornice/datapoint.hh"
#include "tapis/engines/hornice/hypothesis.hh"

namespace tapis::HornICE {

  //*-- LearningFailure
  enum class LearningFailure { inconsistent, insufficient };

  //*-- LearningResult
  using LearningResult = std::variant<Hypothesis, LearningFailure>;

  //*-- Learner
  class Learner {
  public:
    Learner();

    virtual ~Learner();

    //*- properties

    inline DatapointManager &datapoint_manager() { return _datapoints; }

    //*- methods

    virtual LearningResult synthesize(const DatapointConstraints &counterexamples) = 0;

  protected:
    z3::context _context;

  private:
    DatapointManager _datapoints;
  };

} // namespace tapis::HornICE
