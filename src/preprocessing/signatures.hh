//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <algorithm>
#include <stdexcept>
#include <unordered_set>
#include "tapis/problem.hh"
#include "../variables.hh"

namespace tapis::preprocessing::signatures {

  namespace tf = termface::core;
  using Substitution = std::unordered_map<tf::Expr, tf::Expr>;
  using symbols::free_variables;
  using symbols::Variables;

  inline void remove_unused_variables(CHCClause &clause) {
    Variables used, visited;
    std::vector<tf::Expr> bound;
    symbols::collect(clause.guard, bound, used, visited);
    for(const auto &atom: clause.body) symbols::collect(atom, bound, used, visited);
    symbols::collect(clause.head, bound, used, visited);
    std::erase_if(clause.variables, [&](const auto &variable) { return !used.contains(variable); });
  }

  inline void combine(BucketId &role, const BucketId &incoming, std::size_t position) {
    if(incoming == ordinary_bucket) return;
    if(is_mixed_bucket(incoming) || (role != ordinary_bucket && role != incoming)) {
      role = mixed_bucket(position);
    } else {
      role = incoming;
    }
  }

  inline Predicate project(const Predicate &source, const std::vector<std::size_t> &positions) {
    auto &context = source.symbol()->context();
    std::vector<tf::Sort> domain;
    std::vector<ParameterInfo> annotations;
    std::vector<BucketId> buckets;
    for(auto i: positions) {
      domain.push_back(source.parameters()[i]->sort());
      annotations.push_back(source.parameter_info(i));
      auto &role = buckets.emplace_back(ordinary_bucket);
      combine(role, source.parameter_buckets()[i], buckets.size() - 1);
    }
    auto symbol = domain.empty() ? context.Bool.constant(source.name())
                                 : context.UF.constant(source.name(), std::move(domain), context.Bool.sort());
    Predicate result(symbol, std::move(annotations), source.kind());
    result.set_parameter_buckets(std::move(buckets));
    return result;
  }

  inline tf::Expr project_atom(const tf::Expr &atom, const Predicate &target,
                               const std::vector<std::size_t> &positions) {
    const auto &arguments = arguments_of(atom);
    std::vector<tf::Expr> retained;
    for(auto i: positions) retained.push_back(arguments[i]);
    return target.apply(std::move(retained));
  }

  // Capture flags from the original occurrence, even if a substitution later
  // changes an argument or if a shared predicate has a different formal type.
  inline void record(const Problem &problem, const tf::Expr &before, const tf::Expr &after, const Predicate &target,
                     const std::vector<std::size_t> &positions, Problem::ArgumentSignedness &signedness) {
    std::vector<bool> flags;
    bool differs = false;
    for(auto i: positions) {
      auto flag = problem.is_unsigned_argument(before, i);
      differs |= flag != target.parameter_info(flags.size()).is_unsigned;
      flags.push_back(flag);
    }
    if(differs) signedness.emplace(after, std::move(flags));
  }

  template<typename Projections>
  void record_clause(const Problem &problem, const CHCClause &before, const CHCClause &after,
                     const Projections &projections, Problem::ArgumentSignedness &signedness) {
    auto remember = [&](const tf::Expr &atom, const tf::Expr &updated) {
      auto found = projections.find(problem.predicate_of(atom).symbol());
      if(found != projections.end()) {
        record(problem, atom, updated, found->second.reduced, found->second.positions, signedness);
      } else if(auto it = problem.argument_signedness().find(atom); it != problem.argument_signedness().end()) {
        signedness.emplace(updated, it->second);
      }
    };
    for(std::size_t i = 0; i < before.body.size(); ++i) remember(before.body[i], after.body[i]);
    if(!before.is_query()) remember(before.head, after.head);
  }

  // Bind the learned body to the canonical parameters of the original signature.
  template<typename Projections>
  Solution lift(const Projections &projections, Solution solution) {
    for(const auto &[symbol, projection]: projections) {
      Substitution parameters;
      for(std::size_t i = 0; i < projection.positions.size(); ++i) {
        parameters.emplace(projection.reduced.parameters()[i], projection.source.parameters()[projection.positions[i]]);
      }
      auto &reduced = projection.reduced.symbol();
      auto body = symbol->context().substitute_free_constants(solution.at(reduced), std::move(parameters));
      solution.erase(reduced);
      solution.emplace(symbol, std::move(body));
    }
    return solution;
  }

} // namespace tapis::preprocessing::signatures
