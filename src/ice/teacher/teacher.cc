//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/ice/teacher/teacher.hh"

#include <limits>
#include <stdexcept>
#include <utility>
#include "termface/solvers/z3/solver.hh"
#include "tapis/options.hh"

namespace tapis::ice {

  namespace tf = termface::core;

  //*-- Teacher
  Teacher::Teacher(const Problem &problem, DatapointManager &datapoints, unsigned long initial_value_bound)
      : Teacher(problem, datapoints, std::make_unique<termface::solvers::z3::Solver>(problem.context()),
                initial_value_bound) {}

  Teacher::Teacher(const Problem &problem, DatapointManager &datapoints, std::unique_ptr<tf::Solver> solver,
                   unsigned long initial_value_bound)
      : _problem(problem), _extractor(problem, datapoints), _solver(std::move(solver)) {
    if(!_solver || &_solver->context() != &_problem.context()) {
      throw std::invalid_argument("Teacher solver must use the problem context");
    }
    _solver->reset();
    _bounds.max_value = initial_value_bound;
    bool native = false, sized = false;
    for(const auto &predicate: _problem.predicates()) {
      for(const auto &parameter: predicate.parameters()) {
        native |= parameter->sort()->is_array();
        sized |= parameter->sort()->is_sized_array();
      }
    }
    for(const auto &assertion: _problem.assertions()) {
      if(!assertion.chc()) { throw std::invalid_argument("Tapis requires constrained Horn clauses"); }
      for(const auto &variable: assertion.chc()->variables) {
        native |= variable->sort()->is_array();
        sized |= variable->sort()->is_sized_array();
      }
    }
    _native_only = native && !sized;
  }

  TeacherResult Teacher::check(const Hypothesis &hypothesis) {
    if(hypothesis.size() != _problem.predicates().size()) {
      throw std::invalid_argument("Expected a definition for each predicate");
    }
    for(const auto &predicate: _problem.predicates()) {
      auto it = hypothesis.find(&predicate);
      if(it == hypothesis.end() || it->second.predicate() != &predicate ||
         !predicate.accepts_definition(it->second.body())) {
        throw std::invalid_argument("Invalid hypothesis for " + predicate.name());
      }
    }

    // A native array is defined on its entire index sort. There is no
    // finite length to widen, so one search supplies either result.
    if(_native_only) {
      ClauseQuery query(_problem, hypothesis, _bounds, *_solver);
      DatapointConstraints examples;
      auto result = _search(query, QueryMode::unbounded, &examples);
      if(result == tf::CheckResult::sat) { return examples; }
      if(result == tf::CheckResult::unsat) { return Valid{}; }
      return Unknown{};
    }

    constexpr auto limit = std::numeric_limits<unsigned long>::max();
    const bool bound_values = get_options().ice.qdt.bounded_data_values;
    bool unbounded_witness = false;
    while(true) {
      ClauseQuery query(_problem, hypothesis, _bounds, *_solver);
      bool size_witness = false;
      while(true) {
        // Termface integers can exceed the largest representable search bound.
        auto mode = bound_values && _bounds.max_value < limit ? QueryMode::bounded_values : QueryMode::bounded_size;
        DatapointConstraints examples;
        auto result = _search(query, mode, &examples);
        if(result == tf::CheckResult::sat) { return examples; }
        if(result == tf::CheckResult::unknown) { return Unknown{}; }
        if(mode == QueryMode::bounded_size) { break; }

        // A witness at this length remains feasible as the element bound grows.
        if(!size_witness) {
          auto probe = _search(query, QueryMode::bounded_size);
          if(probe == tf::CheckResult::unknown) { return Unknown{}; }
          if(probe == tf::CheckResult::unsat) { break; }
          size_witness = true;
        }
        ++_bounds.max_value;
      }

      // An unbounded violation persists until the learner changes the hypothesis.
      if(!unbounded_witness) {
        auto proof = _search(query, QueryMode::unbounded);
        if(proof == tf::CheckResult::unknown) { return Unknown{}; }
        if(proof == tf::CheckResult::unsat) { return Valid{}; }
        unbounded_witness = true;
      }
      if(_bounds.max_size == limit) { return Unknown{}; }
      ++_bounds.max_size;
    }
  }

  tf::CheckResult Teacher::_search(ClauseQuery &query, QueryMode mode, DatapointConstraints *examples) {
    bool inconclusive = false;
    for(const auto &assertion: _problem.assertions()) {
      const auto &clause = *assertion.chc();
      try {
        tf::Model model;
        auto result = query.check(clause, mode, examples ? &model : nullptr);
        if(result == tf::CheckResult::unsat) { continue; }
        if(result == tf::CheckResult::unknown) {
          inconclusive = true;
          continue;
        }
        if(!examples) { return tf::CheckResult::sat; }
        examples->push_back(_extractor.extract(clause, model));
      } catch(const tf::ModelEvaluationError &) {
        inconclusive = true;
        continue;
      }
      if(!get_options().ice.teacher.multiple_counterexamples) { break; }
    }
    if(examples && !examples->empty()) { return tf::CheckResult::sat; }
    return inconclusive ? tf::CheckResult::unknown : tf::CheckResult::unsat;
  }

} // namespace tapis::ice
