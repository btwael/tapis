//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/pass.hh"

#include <chrono>
#include <stdexcept>
#include <utility>

namespace tapis {

  //*-- ProblemPipeline
  ProblemPipeline::ProblemPipeline(Problem problem) : _source(std::move(problem)), _problem(_source) {}

  void ProblemPipeline::analyze(const AnalysisPass &pass, std::string_view name) {
    auto start = std::chrono::steady_clock::now();
    pass.run(_problem);
    record(name, start);
  }

  void ProblemPipeline::transform(std::unique_ptr<TransformationPass> pass, std::string_view name) {
    if(!pass) { throw std::invalid_argument("Expected a problem transformation"); }
    auto start = std::chrono::steady_clock::now();
    auto transformed = pass->transform(_problem);
    if(&transformed.context() != &_problem.context()) {
      throw std::invalid_argument("Problem transformation changed the Termface context");
    }
    _transformations.push_back(std::move(pass));
    _problem = std::move(transformed);
    record(name, start);
  }

  void ProblemPipeline::record(std::string_view name, std::chrono::steady_clock::time_point start) {
    if(name.empty()) return;
    auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start);
    std::size_t arguments = 0;
    for(const auto &predicate: _problem.predicates()) arguments += predicate.parameters().size();
    _executions.push_back({std::string(name), elapsed.count(), _problem.predicates().size(),
                           _problem.assertions().size(), arguments});
  }

  Solution ProblemPipeline::lift(Solution solution) const {
    for(auto it = _transformations.rbegin(); it != _transformations.rend(); ++it) {
      solution = (*it)->lift(std::move(solution));
    }
    return solution;
  }

} // namespace tapis
