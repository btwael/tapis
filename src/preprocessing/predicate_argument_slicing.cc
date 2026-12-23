//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/preprocessing/predicate_argument_slicing.hh"

#include <functional>
#include <numeric>
#include "signatures.hh"

namespace tapis::preprocessing {

  namespace tf = termface::core;

  namespace {

    // A single Boolean transition predicate has a directional dependency graph:
    // next coordinate i depends on selected current coordinates. Total local
    // gate definitions do not themselves make their inputs observable. Ordinary
    // constraints do, because they control whether a transition is enabled.
    // General/multi-premise clauses retain the conservative slicer below.
    std::optional<std::vector<bool>> functional_requirements(const Problem &problem) {
      if(problem.predicates().size() != 1 || problem.preanalysis()) return std::nullopt;
      const auto &predicate = problem.predicates().front();
      if(predicate.parameters().empty() || std::ranges::any_of(predicate.parameters(), [](const auto &parameter) {
           return !parameter->sort()->is_bool();
         })) {
        return std::nullopt;
      }
      auto &context = predicate.symbol()->context();
      std::vector<bool> required(predicate.parameters().size());
      std::vector<std::vector<std::size_t>> dependencies(required.size());
      for(const auto &assertion: problem.assertions()) {
        const auto &clause = *assertion.chc();
        if(clause.body.empty()) continue; // Initialization is projected by retaining its guard.
        if(clause.body.size() != 1) return std::nullopt;
        auto body = std::dynamic_pointer_cast<tf::UFAppExpr>(clause.body[0]);
        if(body == nullptr || body->uf() != predicate.symbol()) return std::nullopt;
        std::unordered_map<tf::Expr, std::size_t> coordinates;
        for(std::size_t i = 0; i < body->arguments().size(); ++i) {
          const auto &argument = body->arguments()[i];
          if(!argument->is_constant() || std::ranges::find(clause.variables, argument) == clause.variables.end() ||
             !coordinates.emplace(argument, i).second) {
            return std::nullopt;
          }
        }
        std::vector<tf::Expr> parts;
        std::function<void(tf::Expr)> flatten = [&](tf::Expr formula) {
          auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(formula);
          if(app && app->$operator() == context.Bool.operators.And.get()) {
            for(const auto &argument: app->arguments()) flatten(argument);
          } else {
            parts.push_back(std::move(formula));
          }
        };
        flatten(clause.guard);
        std::unordered_map<tf::Expr, tf::Expr> definitions;
        std::unordered_set<tf::Expr> duplicates;
        for(const auto &part: parts) {
          auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(part);
          if(app == nullptr || app->$operator() != context.Bool.operators.eq.get() || app->arguments().size() != 2) {
            continue;
          }
          auto output = app->arguments()[0];
          if(!output->is_constant() || !output->sort()->is_bool() || coordinates.contains(output) ||
             std::ranges::find(clause.variables, output) == clause.variables.end()) {
            continue;
          }
          if(!definitions.emplace(output, app->arguments()[1]).second) duplicates.insert(output);
        }
        for(const auto &output: duplicates) definitions.erase(output);
        std::unordered_map<tf::Expr, unsigned> color;
        std::unordered_map<tf::Expr, std::vector<std::size_t>> memo;
        bool cyclic = false;
        std::function<std::vector<std::size_t>(const tf::Expr &)> inputs = [&](const tf::Expr &expr) {
          if(auto found = coordinates.find(expr); found != coordinates.end()) return std::vector{found->second};
          if(auto found = memo.find(expr); found != memo.end()) return found->second;
          std::vector<std::size_t> result;
          if(color[expr] == 1) {
            cyclic = true;
            // A relational cycle can restrict enabledness. Conservatively keep
            // every state coordinate instead of treating it as a total gate.
            result.resize(required.size());
            std::iota(result.begin(), result.end(), 0);
            return result;
          }
          color[expr] = 1;
          auto append = [&](const tf::Expr &argument) {
            auto used = inputs(argument);
            result.insert(result.end(), used.begin(), used.end());
          };
          if(auto found = definitions.find(expr); found != definitions.end()) {
            append(found->second);
          } else if(auto app = std::dynamic_pointer_cast<tf::AppExpr>(expr)) {
            if(auto uf = std::dynamic_pointer_cast<tf::UFAppExpr>(expr)) append(uf->uf());
            for(const auto &argument: app->arguments()) append(argument);
          } else if(expr->is_quantified()) {
            result.resize(required.size());
            std::iota(result.begin(), result.end(), 0);
          }
          color[expr] = 2;
          std::sort(result.begin(), result.end());
          result.erase(std::unique(result.begin(), result.end()), result.end());
          memo.emplace(expr, result);
          return result;
        };
        for(const auto &[output, _]: definitions) inputs(output);
        if(cyclic) return std::nullopt;
        for(const auto &part: parts) {
          auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(part);
          bool definition = app && app->$operator() == context.Bool.operators.eq.get() &&
                            app->arguments().size() == 2 && definitions.contains(app->arguments()[0]) &&
                            definitions.at(app->arguments()[0]) == app->arguments()[1];
          if(definition) continue;
          for(auto position: inputs(part)) required[position] = true;
        }
        if(!clause.is_query()) {
          auto head = std::dynamic_pointer_cast<tf::UFAppExpr>(clause.head);
          if(head == nullptr || head->uf() != predicate.symbol()) return std::nullopt;
          for(std::size_t i = 0; i < required.size(); ++i) {
            auto used = inputs(head->arguments()[i]);
            dependencies[i].insert(dependencies[i].end(), used.begin(), used.end());
          }
        }
      }
      bool changed;
      do {
        changed = false;
        for(std::size_t i = 0; i < required.size(); ++i) {
          if(!required[i]) continue;
          for(auto dependency: dependencies[i]) {
            if(!required[dependency]) {
              required[dependency] = true;
              changed = true;
            }
          }
        }
      } while(changed);
      return required;
    }

    //*-- Occurrences
    struct Occurrences {
      std::vector<std::size_t> positions;
      std::size_t premises = 0;
      bool required = false;
    };

    // Flatten predicate positions into vertices. Positions occupied by one
    // clause variable move together, including across predicate boundaries.
    std::vector<bool> required_positions(const Problem &problem,
                                         const std::unordered_map<tf::Expr, std::size_t> &offsets, std::size_t count) {
      if(auto functional = functional_requirements(problem)) return std::move(*functional);
      std::vector<std::vector<std::size_t>> dependencies(count);
      std::vector<bool> required(count);
      std::vector<std::size_t> pending;
      auto require = [&](std::size_t position) {
        if(required[position]) return;
        required[position] = true;
        pending.push_back(position);
      };

      // Slicing can run again after invariant strengthening and merging.
      // Keep every parameter used by a surviving invariant.
      if(problem.preanalysis()) {
        for(const auto &predicate: problem.predicates()) {
          const auto &symbol = predicate.symbol();
          auto used = signatures::free_variables(problem.preanalysis()->invariants.at(symbol));
          for(std::size_t i = 0; i < predicate.parameters().size(); ++i) {
            if(used.contains(predicate.parameters()[i])) require(offsets.at(symbol) + i);
          }
        }
      }

      for(const auto &assertion: problem.assertions()) {
        const auto &clause = *assertion.chc();
        std::unordered_map<tf::Expr, Occurrences> variables;
        for(const auto &variable: clause.variables) variables.try_emplace(variable);
        auto observe = [&](const tf::Expr &expression) {
          for(const auto &symbol: signatures::free_variables(expression)) {
            if(auto it = variables.find(symbol); it != variables.end()) it->second.required = true;
          }
        };
        observe(clause.guard);
        auto inspect = [&](const tf::Expr &atom, bool premise) {
          auto base = offsets.at(problem.predicate_of(atom).symbol());
          const auto &arguments = arguments_of(atom);
          for(std::size_t i = 0; i < arguments.size(); ++i) {
            auto variable = variables.find(arguments[i]);
            if(variable != variables.end()) {
              variable->second.positions.push_back(base + i);
              if(premise) ++variable->second.premises;
            } else {
              // Literals and compound arguments constrain the matched tuple.
              require(base + i);
              observe(arguments[i]);
            }
          }
        };
        if(!clause.is_query()) inspect(clause.head, false);
        for(const auto &atom: clause.body) inspect(atom, true);

        for(const auto &[symbol, uses]: variables) {
          if(uses.positions.empty()) continue;
          auto first = uses.positions.front();
          // Repeated variables within one premise also impose a join.
          if(uses.required || uses.premises > 1) require(first);
          for(auto position: uses.positions) {
            if(position == first) continue;
            dependencies[first].push_back(position);
            dependencies[position].push_back(first);
          }
        }
      }

      while(!pending.empty()) {
        auto position = pending.back();
        pending.pop_back();
        for(auto neighbor: dependencies[position]) require(neighbor);
      }
      return required;
    }

  } // namespace

  //*-- PredicateArgumentSlicing
  Problem PredicateArgumentSlicing::transform(const Problem &problem) {
    _slices.clear();
    for(const auto &assertion: problem.assertions()) {
      if(!assertion.chc()) throw std::invalid_argument("Predicate argument slicing requires Horn clauses");
    }
    std::unordered_map<tf::Expr, std::size_t> offsets;
    std::size_t count = 0;
    for(const auto &predicate: problem.predicates()) {
      offsets.emplace(predicate.symbol(), count);
      count += predicate.parameters().size();
    }
    auto required = required_positions(problem, offsets, count);
    std::vector<Predicate> predicates;
    for(const auto &predicate: problem.predicates()) {
      auto offset = offsets.at(predicate.symbol());
      std::vector<std::size_t> positions;
      for(std::size_t i = 0; i < predicate.parameters().size(); ++i) {
        if(required[offset + i]) positions.push_back(i);
      }
      if(positions.size() == predicate.parameters().size()) {
        predicates.push_back(predicate);
      } else {
        predicates.push_back(signatures::project(predicate, positions));
        _slices.emplace(predicate.symbol(), Slice{predicate, predicates.back(), std::move(positions)});
      }
    }
    if(_slices.empty()) return problem;

    auto rewrite = [&](tf::Expr &atom) {
      auto found = _slices.find(problem.predicate_of(atom).symbol());
      if(found == _slices.end()) return false;
      const auto &slice = found->second;
      atom = signatures::project_atom(atom, slice.reduced, slice.positions);
      return true;
    };
    std::vector<Assertion> assertions;
    Problem::ArgumentSignedness signedness;
    for(const auto &assertion: problem.assertions()) {
      auto clause = *assertion.chc();
      bool changed = false;
      for(auto &atom: clause.body) changed |= rewrite(atom);
      if(!clause.is_query()) changed |= rewrite(clause.head);
      signatures::record_clause(problem, *assertion.chc(), clause, _slices, signedness);
      if(changed) {
        signatures::remove_unused_variables(clause);
        assertions.emplace_back(std::move(clause));
      } else {
        assertions.push_back(assertion);
      }
    }
    Problem result(problem.context(), std::move(predicates), std::move(assertions), std::move(signedness));
    if(problem.preanalysis()) {
      auto analysis = *problem.preanalysis();
      for(const auto &[symbol, slice]: _slices) {
        signatures::Substitution parameters;
        for(std::size_t i = 0; i < slice.positions.size(); ++i) {
          parameters.emplace(slice.source.parameters()[slice.positions[i]], slice.reduced.parameters()[i]);
        }
        auto invariant = problem.context().substitute_free_constants(analysis.invariants.at(symbol), parameters);
        analysis.invariants.erase(symbol);
        analysis.invariants.emplace(slice.reduced.symbol(), std::move(invariant));
      }
      result.set_preanalysis(std::move(analysis));
    }
    return result;
  }

  Solution PredicateArgumentSlicing::lift(Solution solution) const {
    return signatures::lift(_slices, std::move(solution));
  }

} // namespace tapis::preprocessing
