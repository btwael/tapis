//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/preprocessing/predicate_argument_merging.hh"

#include <functional>
#include <numeric>
#include "tapis/analysis/parameter_equalities.hh"
#include "signatures.hh"

namespace tapis::preprocessing {

  namespace tf = termface::core;

  namespace {

    // Integer equality classes refer only to actual parameters. In particular,
    // equality of two array lengths never identifies the arrays themselves.
    // The Boolean partition also tracks complements and a distinguished false.
    std::vector<tf::Expr> representatives(const Predicate &predicate, const tf::Expr &invariant) {
      auto &context = invariant->context();
      auto classes = analysis::parameter_equalities(predicate.parameters(), invariant);
      std::vector<tf::Expr> result;
      std::unordered_map<tf::Expr, std::size_t> indices;
      std::vector<std::size_t> parent(predicate.parameters().size() + 1);
      std::vector<bool> parity(parent.size());
      std::iota(parent.begin(), parent.end(), 0);
      for(std::size_t i = 0; i < predicate.parameters().size(); ++i) {
        indices.emplace(predicate.parameters()[i], i + 1);
        result.push_back(predicate.parameters()[classes[i]]);
      }
      auto find = [&](std::size_t index) {
        bool difference = false;
        while(parent[index] != index) {
          difference = difference != parity[index];
          index = parent[index];
        }
        return std::pair{index, difference};
      };
      auto merge = [&](std::size_t a, std::size_t b, bool difference) {
        auto [ar, ap] = find(a);
        auto [br, bp] = find(b);
        if(ar == br) return; // An inconsistent certified invariant denotes an unreachable predicate.
        if(ar < br) std::swap(ar, br);
        parent[ar] = br;
        parity[ar] = difference != (ap != bp);
      };
      using Literal = std::optional<std::pair<std::size_t, bool>>;
      std::function<Literal(const tf::Expr &)> term = [&](const tf::Expr &expr) -> Literal {
        if(expr->sy_equals(context.Bool.False())) return std::pair{std::size_t(0), false};
        if(expr->sy_equals(context.Bool.True())) return std::pair{std::size_t(0), true};
        if(auto found = indices.find(expr); found != indices.end() && expr->sort()->is_bool()) {
          return std::pair{found->second, false};
        }
        auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(expr);
        if(app && app->$operator() == context.Bool.operators.Not.get()) {
          if(auto result = term(app->arguments()[0])) {
            result->second = !result->second;
            return result;
          }
        }
        return std::nullopt;
      };
      std::vector<tf::Expr> pending{invariant};
      while(!pending.empty()) {
        auto formula = pending.back();
        pending.pop_back();
        if(auto literal = term(formula)) {
          merge(literal->first, 0, !literal->second);
          continue;
        }
        auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(formula);
        if(app == nullptr) continue;
        if(app->$operator() == context.Bool.operators.And.get()) {
          pending.insert(pending.end(), app->arguments().begin(), app->arguments().end());
        } else if(app->$operator() == context.Bool.operators.eq.get() && !app->arguments().empty()) {
          auto left = term(app->arguments()[0]);
          for(std::size_t i = 1; left && i < app->arguments().size(); ++i) {
            if(auto right = term(app->arguments()[i])) {
              merge(left->first, right->first, left->second != right->second);
            }
          }
        }
      }
      for(std::size_t i = 0; i < result.size(); ++i) {
        if(!predicate.parameters()[i]->sort()->is_bool()) continue;
        auto [root, negative] = find(i + 1);
        auto value = root == 0 ? context.Bool.False() : predicate.parameters()[root - 1];
        result[i] = negative ? context.Not(value) : value;
      }
      return result;
    }

    // Only unconditional class equalities bind variables. For (= a b c), inspect
    // the pairs a = b and a = c, but keep the whole equality during substitution.
    // Prefer the earlier clause variable when both sides are variables.
    std::optional<std::pair<tf::Expr, tf::Expr>> binding(const tf::Expr &guard,
                                                         const std::unordered_map<tf::Expr, std::size_t> &variables) {
      auto &context = guard->context();
      std::vector<tf::Expr> pending{guard};
      while(!pending.empty()) {
        auto formula = pending.back();
        pending.pop_back();
        auto operation = std::dynamic_pointer_cast<tf::OpAppExpr>(formula);
        if(operation == nullptr) continue;
        if(operation->$operator() == context.Bool.operators.And.get()) {
          pending.insert(pending.end(), operation->arguments().begin(), operation->arguments().end());
          continue;
        }
        if(operation->$operator() != context.Bool.operators.eq.get()) continue;
        const auto &arguments = operation->arguments();
        for(std::size_t i = 1; i < arguments.size(); ++i) {
          for(bool reverse: {false, true}) {
            const auto &variable = arguments[reverse ? i : 0];
            const auto &replacement = arguments[reverse ? 0 : i];
            auto found = variables.find(variable);
            if(found == variables.end()) continue;
            auto other = variables.find(replacement);
            if(other != variables.end() && found->second <= other->second) continue;
            if(signatures::free_variables(replacement).contains(variable)) continue;
            return std::pair{variable, replacement};
          }
        }
      }
      return std::nullopt;
    }

    // forall x. (x = t && G(x) && B(x) => H(x)) is equivalent to
    // G(t) && B(t) => H(t) when t has no free x. Substitute throughout the clause,
    // preserving all other conjuncts and avoiding capture inside theory binders.
    void propagate_equalities(CHCClause &clause, tf::Expr equalities) {
      auto &context = clause.guard->context();
      std::unordered_map<tf::Expr, std::size_t> variables;
      for(std::size_t i = 0; i < clause.variables.size(); ++i) variables.emplace(clause.variables[i], i);
      while(auto found = binding(equalities, variables)) {
        const auto &[variable, replacement] = *found;
        signatures::Substitution substitution{{variable, replacement}};
        equalities = context.substitute_free_constants(equalities, substitution);
        clause.guard = context.substitute_free_constants(clause.guard, substitution);
        for(auto &atom: clause.body) atom = context.substitute_free_constants(atom, substitution);
        clause.head = context.substitute_free_constants(clause.head, substitution);
        variables.erase(variable);
      }
      clause.guard = context.simplify(clause.guard);
      signatures::remove_unused_variables(clause);
    }

  } // namespace

  //*-- PredicateArgumentMerging
  Problem PredicateArgumentMerging::transform(const Problem &problem) {
    _merges.clear();
    const auto &analysis = problem.preanalysis();
    if(!analysis || !analysis->certified || !analysis->strengthened) return problem;
    for(const auto &assertion: problem.assertions()) {
      if(!assertion.chc()) throw std::invalid_argument("Predicate argument merging requires Horn clauses");
    }
    auto &context = problem.context();
    auto updated = *analysis;
    std::vector<Predicate> predicates;
    for(const auto &predicate: problem.predicates()) {
      const auto &symbol = predicate.symbol();
      const auto &invariant = analysis->invariants.at(symbol);
      auto replacements = representatives(predicate, invariant);
      std::vector<std::size_t> positions;
      for(std::size_t i = 0; i < replacements.size(); ++i) {
        if(replacements[i] == predicate.parameters()[i]) positions.push_back(i);
      }
      if(positions.size() == replacements.size()) {
        predicates.push_back(predicate);
        continue;
      }

      auto reduced = signatures::project(predicate, positions);
      auto buckets = reduced.parameter_buckets();
      signatures::Substitution retained;
      for(std::size_t i = 0; i < positions.size(); ++i) {
        retained.emplace(predicate.parameters()[positions[i]], reduced.parameters()[i]);
      }
      auto parameters = retained;
      for(std::size_t i = 0; i < replacements.size(); ++i) {
        if(replacements[i] == predicate.parameters()[i]) continue;
        auto used = signatures::free_variables(replacements[i]);
        for(std::size_t j = 0; j < positions.size(); ++j) {
          if(used.contains(predicate.parameters()[positions[j]])) {
            signatures::combine(buckets[j], predicate.parameter_buckets()[i], j);
          }
        }
        parameters.emplace(predicate.parameters()[i], context.substitute_free_constants(replacements[i], retained));
      }
      reduced.set_parameter_buckets(std::move(buckets));
      auto projected = context.simplify(context.substitute_free_constants(invariant, std::move(parameters)));
      updated.invariants.erase(symbol);
      updated.invariants.emplace(reduced.symbol(), std::move(projected));
      predicates.push_back(reduced);
      _merges.emplace(symbol, Merge{predicate, std::move(reduced), std::move(positions), std::move(replacements)});
    }
    if(_merges.empty()) return problem;

    // Strengthening establishes these class equations for premises. Joint
    // inductiveness establishes them at heads. Keep them in the guard even
    // when an occurrence supplies compound or repeated arguments.
    std::vector<Assertion> assertions;
    Problem::ArgumentSignedness signedness;
    for(const auto &assertion: problem.assertions()) {
      auto clause = *assertion.chc();
      std::vector<tf::Expr> conditions;
      auto rewrite = [&](tf::Expr &atom) {
        auto found = _merges.find(problem.predicate_of(atom).symbol());
        if(found == _merges.end()) return;
        const auto &merge = found->second;
        const auto &arguments = arguments_of(atom);
        const auto &parameters = merge.source.parameters();
        signatures::Substitution actuals;
        for(auto position: merge.positions) actuals.emplace(parameters[position], arguments[position]);
        for(std::size_t i = 0; i < parameters.size(); ++i) {
          if(merge.replacements[i] == parameters[i]) continue;
          auto value = context.substitute_free_constants(merge.replacements[i], actuals);
          conditions.push_back(context.eq(arguments[i], value));
        }
        atom = signatures::project_atom(atom, merge.reduced, merge.positions);
      };
      for(auto &atom: clause.body) rewrite(atom);
      if(!clause.is_query()) rewrite(clause.head);
      bool changed = !conditions.empty();
      if(changed) {
        auto equalities = context.And(std::move(conditions));
        clause.guard = context.And(clause.guard, equalities);
        propagate_equalities(clause, std::move(equalities));
      }
      signatures::record_clause(problem, *assertion.chc(), clause, _merges, signedness);
      if(!changed) {
        assertions.push_back(assertion);
      } else {
        assertions.emplace_back(std::move(clause));
      }
    }
    Problem result(context, std::move(predicates), std::move(assertions), std::move(signedness));
    result.set_preanalysis(std::move(updated));
    return result;
  }

  Solution PredicateArgumentMerging::lift(Solution solution) const {
    // The preceding strengthening pass restores the original invariant conjunct.
    return signatures::lift(_merges, std::move(solution));
  }

} // namespace tapis::preprocessing
