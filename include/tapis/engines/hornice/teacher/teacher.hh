//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <memory>
#include <variant>
#include "tapis/engines/engine.hh"
#include "tapis/engines/hornice/teacher/clause_query.hh"
#include "tapis/engines/hornice/teacher/datapoint_extractor.hh"

namespace tapis::HornICE {

  //*-- TeacherResult
  struct Valid {};
  using TeacherResult = std::variant<Valid, DatapointConstraints, Unknown>;

  //*-- Teacher
  class Teacher {
  public:
    Teacher(const Problem &problem, DatapointManager &datapoints, unsigned long initial_value_bound = 0);

    Teacher(const Problem &problem, DatapointManager &datapoints, std::unique_ptr<termface::core::Solver> solver,
            unsigned long initial_value_bound = 0);

    //*- methods

    TeacherResult check(const Hypothesis &hypothesis);

  private:
    const Problem &_problem;
    DatapointExtractor _extractor;
    SearchBounds _bounds;
    std::unique_ptr<termface::core::Solver> _solver;

    //*- methods

    /// With no output, stop at the first violating clause without decoding a model.
    termface::core::CheckResult _search(ClauseQuery &query, QueryMode mode, DatapointConstraints *examples = nullptr);
  };

} // namespace tapis::HornICE
