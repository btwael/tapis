//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <memory>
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

  //*-- QuerySlice
  /// Keep the rules needed by the queries, dropping guards that are literally false.
  class QuerySlice: public TransformationPass {
  public:
    //*- methods

    Problem transform(const Problem &problem) override;

    Solution lift(Solution solution) const override;

  private:
    std::vector<termface::core::Expr> _removed;
  };

  //*-- ProblemPipeline
  class ProblemPipeline {
  public:
    explicit ProblemPipeline(Problem problem);

    //*- properties

    inline const Problem &problem() const {
      return _problem;
    }

    //*- methods

    void analyze(const AnalysisPass &pass);

    void transform(std::unique_ptr<TransformationPass> pass);

    /// Reconstruct the original interpretations in reverse transformation order.
    Solution lift(Solution solution) const;

  private:
    Problem _problem;
    std::vector<std::unique_ptr<TransformationPass>> _transformations;
  };

}
