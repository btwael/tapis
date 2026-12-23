//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/analysis/absint/invariants.hh"

#include <algorithm>
#include <stdexcept>

namespace tapis::analysis::absint {

  namespace tf = termface::core;

  namespace {

    bool proves(tf::Solver &solver, const tf::Expr &premise, const tf::Expr &conclusion) {
      try {
        solver.reset();
        solver.add(premise);
        solver.add(solver.context().Not(conclusion));
        return solver.check() == tf::CheckResult::unsat;
      } catch(const std::runtime_error &) { return false; } catch(const std::logic_error &) {
        return false;
      }
    }

    // Treat quantified formulas as single candidates. Their internal conjuncts
    // are not independently scoped over the predicate's formal parameters.
    void split(const tf::Expr &formula, std::vector<tf::Expr> &parts) {
      auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(formula);
      if(app && app->$operator() == formula->context().Bool.operators.And.get()) {
        for(const auto &argument: app->arguments()) split(argument, parts);
      } else if(!formula->sy_equals(formula->context().Bool.True())) {
        parts.push_back(formula);
      }
    }

    tf::Expr premise(const Problem &problem, const CHCClause &clause, const Solution &invariants) {
      std::vector<tf::Expr> conditions{clause.guard};
      for(const auto &atom: clause.body) conditions.push_back(instantiate(problem, invariants, atom));
      return problem.context().And(std::move(conditions));
    }

  } // namespace

  //*-- is_inductive()
  bool is_inductive(const Problem &problem, const Solution &invariants, tf::Solver &solver) {
    auto complete = invariants;
    for(const auto &predicate: problem.predicates()) {
      auto [it, added] = complete.try_emplace(predicate.symbol(), problem.context().Bool.True());
      if(!added && !predicate.accepts_definition(it->second)) return false;
    }
    for(const auto &assertion: problem.assertions()) {
      if(!assertion.chc()) return false;
      const auto &clause = *assertion.chc();
      if(clause.is_query()) continue;
      auto head = instantiate(problem, complete, clause.head);
      if(!proves(solver, premise(problem, clause, complete), head)) return false;
    }
    return true;
  }

  //*-- filter_candidates()
  Solution filter_candidates(const Problem &problem, const Solution &proposed, const Solution &known,
                             tf::Solver &solver) {
    std::unordered_map<tf::Expr, std::vector<tf::Expr>> candidates;
    for(const auto &predicate: problem.predicates()) {
      auto &parts = candidates[predicate.symbol()];
      auto it = proposed.find(predicate.symbol());
      if(it == proposed.end() || !it->second) continue;
      split(it->second, parts);
      std::erase_if(parts, [&](const auto &part) { return !predicate.accepts_definition(part); });
    }

    Solution current;
    bool changed;
    do {
      // Predicates may support one another. Within a round use the same
      // assumptions for every rule, even when a candidate was just rejected.
      for(const auto &predicate: problem.predicates()) {
        auto parts = candidates.at(predicate.symbol());
        if(auto it = known.find(predicate.symbol()); it != known.end()) parts.push_back(it->second);
        current[predicate.symbol()] = parts.empty()       ? problem.context().Bool.True()
                                      : parts.size() == 1 ? parts.front()
                                                          : problem.context().And(std::move(parts));
      }
      changed = false;
      for(const auto &assertion: problem.assertions()) {
        if(!assertion.chc()) throw std::invalid_argument("Invariant filtering requires CHCs");
        const auto &clause = *assertion.chc();
        if(clause.is_query()) continue;
        const auto &symbol = problem.predicate_of(clause.head).symbol();
        auto &parts = candidates.at(symbol);
        if(parts.empty()) continue;
        auto body = premise(problem, clause, current);
        auto removed = std::erase_if(parts, [&](const auto &candidate) {
          auto head = instantiate(problem, {{symbol, candidate}}, clause.head);
          return !proves(solver, body, head);
        });
        changed |= removed != 0;
      }
      // Removing a candidate weakens the premises. Recheck all survivors
      // until a full round establishes their joint inductiveness.
    } while(changed);
    return current;
  }

} // namespace tapis::analysis::absint
