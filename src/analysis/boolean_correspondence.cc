//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/analysis/boolean_correspondence.hh"

#include <algorithm>
#include <chrono>
#include <map>
#include <memory>
#include <stdexcept>
#include <unordered_map>
#include "tapis/options.hh"
#include "termface/z3.hh"

namespace tapis::analysis {

  namespace tf = termface::core;

  namespace {

    using tf::Expr;

    //*-- Partition
    struct Partition {
      const Predicate *predicate;
      std::vector<std::size_t> positions;
      std::vector<std::size_t> classes;
      std::vector<bool> polarity;
      bool observed = false;

      explicit Partition(const Predicate &predicate) : predicate(&predicate) {
        for(std::size_t i = 0; i < predicate.parameters().size(); ++i) {
          if(predicate.parameters()[i]->sort()->is_bool()) { positions.push_back(i); }
        }
        // The last coordinate is the distinguished Boolean false.
        classes.resize(positions.size() + 1);
        polarity.resize(classes.size());
      }

      //*- methods

      Expr formula() const {
        auto &context = predicate->symbol()->context();
        if(positions.empty()) { return context.Bool.True(); }
        // An unobserved predicate initially denotes bottom. Incoming facts and
        // rules seed it; an unreachable recursive component may remain bottom.
        if(!observed) { return context.Bool.False(); }
        std::map<std::size_t, Expr> representatives;
        representatives.emplace(classes.back(), context.Bool.False());
        std::vector<Expr> conditions;
        for(std::size_t i = 0; i < positions.size(); ++i) {
          auto parameter = predicate->parameters()[positions[i]];
          auto signed_parameter = polarity[i] ? context.Not(parameter) : parameter;
          auto [entry, inserted] = representatives.emplace(classes[i], signed_parameter);
          if(!inserted) { conditions.push_back(context.eq(signed_parameter, entry->second)); }
        }
        return conditions.empty() ? context.Bool.True() : context.And(std::move(conditions));
      }

      void observe(const std::vector<Expr> &arguments, const tf::Model &model) {
        std::vector<bool> values(classes.size());
        auto &context = predicate->symbol()->context();
        for(std::size_t i = 0; i < positions.size(); ++i) {
          values[i] = model->eval(arguments[positions[i]])->equals(context.Bool.value(true));
        }
        if(!observed) {
          polarity = values;
          observed = true;
          return;
        }
        std::map<std::pair<std::size_t, bool>, std::size_t> refined;
        for(std::size_t i = 0; i < classes.size(); ++i) {
          auto [entry, _] = refined.try_emplace({classes[i], values[i] != polarity[i]}, refined.size());
          classes[i] = entry->second;
        }
      }
    };

    struct Rule {
      const CHCClause &clause;
      std::unique_ptr<tf::Solver> solver;
    };

  } // namespace

  //*-- BooleanCorrespondence
  void BooleanCorrespondence::run(Problem &problem) const {
    using Clock = std::chrono::steady_clock;
    const auto &options = get_options().analysis;
    auto budget = options.boolean_correspondence_budget_ms;
    auto deadline = budget == 0 ? Clock::time_point::max() : Clock::now() + std::chrono::milliseconds(budget);
    auto &context = problem.context();

    std::unordered_map<Expr, Partition> partitions;
    bool applicable = false;
    for(const auto &predicate: problem.predicates()) {
      auto [it, inserted] = partitions.try_emplace(predicate.symbol(), predicate);
      applicable |= !it->second.positions.empty();
    }
    if(!applicable) return;

    const auto &prior = problem.preanalysis();
    const auto *known = prior && prior->certified ? &prior->invariants : nullptr;
    try {
      std::vector<Rule> rules;
      for(const auto &assertion: problem.assertions()) {
        if(!assertion.chc()) return;
        const auto &clause = *assertion.chc();
        if(clause.is_query() || partitions.at(problem.predicate_of(clause.head).symbol()).positions.empty()) continue;
        if(Clock::now() >= deadline) return;
        auto solver = std::make_unique<termface::Z3Solver>(context);
        solver->add(clause.guard);
        if(known) {
          for(const auto &atom: clause.body) solver->add(instantiate(problem, *known, atom));
        }
        rules.push_back({clause, std::move(solver)});
      }

      Solution current;
      for(const auto &[symbol, partition]: partitions) current.emplace(symbol, partition.formula());
      bool changed = true;
      while(changed) {
        changed = false;
        for(auto &[clause, solver]: rules) {
          auto timeout = options.boolean_correspondence_timeout_ms;
          if(budget != 0) {
            auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
            if(remaining <= 0) return;
            timeout = timeout == 0 ? unsigned(remaining) : std::min(timeout, unsigned(remaining));
          }
          solver->set_timeout(timeout);
          std::vector<Expr> assumptions;
          for(const auto &atom: clause.body) assumptions.push_back(instantiate(problem, current, atom));
          assumptions.push_back(context.Not(instantiate(problem, current, clause.head)));
          auto result = solver->check(std::move(assumptions));
          if(result == tf::CheckResult::unknown) return;
          if(result == tf::CheckResult::sat) {
            auto symbol = problem.predicate_of(clause.head).symbol();
            auto &partition = partitions.at(symbol);
            partition.observe(arguments_of(clause.head), solver->model());
            current[symbol] = partition.formula();
            changed = true;
          }
        }
      }

      // Earlier proofs may depend on candidates weakened later. Publish only
      // after a full pass proves every rule against the same final family.
      if(known) {
        for(auto &[symbol, formula]: current) { formula = context.simplify(context.And(known->at(symbol), formula)); }
      }
      problem.set_preanalysis({std::move(current), true, true, false});
    } catch(const std::runtime_error &) {
      // Unsupported solver inputs leave earlier certified facts intact.
    } catch(const std::logic_error &) {
      // A model that cannot be decoded is inconclusive.
    }
  }

} // namespace tapis::analysis
