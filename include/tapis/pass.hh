//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <chrono>
#include <memory>
#include <string_view>
#include <unordered_map>
#include <vector>
#include "tapis/problem.hh"

namespace tapis {

  //*-- AnalysisPass
  class AnalysisPass {
  public:
    virtual ~AnalysisPass() = default;

    //*- methods

    virtual void run(Problem &problem) const = 0;
  };

  //*-- ProblemAnalysis
  class ProblemAnalysis: public AnalysisPass {
  public:
    //*- methods

    void run(Problem &problem) const override;
  };

  //*-- TransformationPass
  class TransformationPass {
  public:
    virtual ~TransformationPass() = default;

    //*- methods

    /// A transformation retains the information needed to reconstruct a solution.
    virtual Problem transform(const Problem &problem) = 0;

    virtual Solution lift(Solution solution) const = 0;
  };

  //*-- PassExecution
  struct PassExecution {
    std::string name;
    double seconds;
    std::size_t predicates, assertions, arguments;
  };

  //*-- ProblemPipeline
  class ProblemPipeline {
  public:
    explicit ProblemPipeline(Problem problem);

    //*- properties

    inline const Problem &source_problem() const {
      return _source;
    }

    inline const std::vector<PassExecution> &executions() const {
      return _executions;
    }

    inline const Problem &problem() const {
      return _problem;
    }

    //*- methods

    void analyze(const AnalysisPass &pass, std::string_view name = {});

    void transform(std::unique_ptr<TransformationPass> pass, std::string_view name = {});

    /// Reconstruct the original interpretations in reverse transformation order.
    Solution lift(Solution solution) const;

  private:
    Problem _source, _problem;
    std::vector<PassExecution> _executions;
    std::vector<std::unique_ptr<TransformationPass>> _transformations;

    //*- methods

    void record(std::string_view name, std::chrono::steady_clock::time_point start);
  };

}
