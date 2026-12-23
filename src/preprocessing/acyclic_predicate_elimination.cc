//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/preprocessing/acyclic_predicate_elimination.hh"

#include <algorithm>
#include <stdexcept>
#include <utility>
#include "signatures.hh"
#include "tapis/options.hh"
#include "termface/z3.hh"

namespace tapis::preprocessing {

  namespace tf = termface::core;

  using tf::Expr;

  namespace {

    bool contains_quantifier(const Expr &expr) {
      if(expr->is_quantified()) { return true; }
      auto application = std::dynamic_pointer_cast<tf::AppExpr>(expr);
      return application != nullptr && std::ranges::any_of(application->arguments(), contains_quantifier);
    }

    bool bool_int_formula(const Expr &expr) {
      // Residual QE is supported here only for Bool/Int expressions without UF
      // applications. Other theories may still succeed through equality substitution.
      if(!expr->sort()->is_bool() && !expr->sort()->is_int()) { return false; }
      if(std::dynamic_pointer_cast<tf::UFAppExpr>(expr) != nullptr) { return false; }
      auto application = std::dynamic_pointer_cast<tf::OpAppExpr>(expr);
      return application == nullptr || std::ranges::all_of(application->arguments(), bool_int_formula);
    }

    std::optional<Expr> remove_quantifiers(const Expr &formula);

    std::optional<Expr> project(Expr formula, std::vector<Expr> variables) {
      auto &context = formula->context();
      formula = context.simplify(std::move(formula));
      // Return a quantifier-free formula equivalent to exists variables. formula.
      // A conjunct x = t lets us remove witness x by replacing it with t everywhere:
      // exists x. x = t && F(x) is F(t), provided t does not contain x.
      // Only variables in the witness list may be removed; canonical inputs remain
      // free. An equality under a disjunction is not a binding, and x = f(x) cannot
      // be solved this way. Repeat so one substitution can expose another binding.
      while(!variables.empty()) {
        auto conjunction = std::dynamic_pointer_cast<tf::OpAppExpr>(formula);
        auto conjuncts = conjunction != nullptr && conjunction->$operator() == context.Bool.operators.And.get()
                                 ? conjunction->arguments()
                                 : std::vector{formula};
        bool substituted = false;
        for(std::size_t i = 0; i < conjuncts.size() && !substituted; ++i) {
          auto equality = std::dynamic_pointer_cast<tf::OpAppExpr>(conjuncts[i]);
          if(equality == nullptr || equality->$operator() != context.Bool.operators.eq.get() ||
             equality->arguments().size() < 2) {
            continue;
          }
          for(std::size_t side = 0; side < 2; ++side) {
            const auto &variable = equality->arguments()[side];
            const auto &replacement = equality->arguments()[1 - side];
            if(std::ranges::find(variables, variable) == variables.end() ||
               signatures::free_variables(replacement).contains(variable)) {
              continue;
            }
            std::erase(variables, variable);
            // The chosen pair justifies replacing this witness, but an equality
            // can have more operands: (= x y z) also requires y = z after x := y.
            // Remove only the chosen operand; discard the entire conjunct only
            // when the original equality was binary.
            auto arguments = equality->arguments();
            arguments.erase(arguments.begin() + side);
            if(arguments.size() == 1) {
              conjuncts.erase(conjuncts.begin() + i);
            } else {
              conjuncts[i] = context.eq(std::move(arguments));
            }
            formula = conjuncts.empty() ? context.Bool.True() : context.And(std::move(conjuncts));
            formula = context.simplify(context.substitute_free_constants(formula, {{variable, replacement}}));
            substituted = true;
            break;
          }
        }
        if(!substituted) { break; }
      }

      // Remove quantifiers already inside the guard before projecting any remaining
      // clause witnesses. A witness that no longer occurs needs no QE call.
      auto unquantified = remove_quantifiers(formula);
      if(!unquantified) { return std::nullopt; }
      formula = context.simplify(std::move(*unquantified));
      auto free = signatures::free_variables(formula);
      std::erase_if(variables, [&free](const auto &variable) { return !free.contains(variable); });
      if(variables.empty()) { return formula; }
      // If substitution was insufficient, attempt exact Bool/Int QE with a time
      // limit per call. Unsupported theories, timeout, or residual quantifiers mean
      // failure, never an approximation: the caller will retain the predicate.
      if(!bool_int_formula(formula) || !std::ranges::all_of(variables, [](const auto &variable) {
           return variable->sort()->is_bool() || variable->sort()->is_int();
         })) {
        return std::nullopt;
      }
      try {
        termface::Z3Solver solver(context);
        solver.set_timeout(get_options().preprocessing.acyclic_predicate_elimination_qe_timeout_ms);
        auto result = context.simplify(solver.qe(context.exists(std::move(variables), std::move(formula))));
        if(!contains_quantifier(result)) { return result; }
      } catch(const std::runtime_error &) {
        // Timeout or unsupported QE: leave this predicate in the problem.
      } catch(const std::logic_error &) {
        // An unsupported decoder result is also a failed exact projection.
      }
      return std::nullopt;
    }

    std::optional<Expr> remove_quantifiers(const Expr &formula) {
      // Guards and argument terms may themselves contain quantified subformulas.
      // Project each binder recursively, rebuilding its enclosing expression only
      // after every child succeeds. Any unsupported child rejects the definition.
      auto &context = formula->context();
      if(auto quantified = std::dynamic_pointer_cast<tf::QuantifiedExpr>(formula)) {
        bool universal = quantified->quantifier() == tf::Quantifier::forall;
        // forall x. F is the negation of exists x. !F; both projections must be exact.
        auto body = universal ? context.Not(quantified->formula()) : quantified->formula();
        auto projected = project(std::move(body), quantified->variables());
        if(!projected) { return std::nullopt; }
        return universal ? context.simplify(context.Not(*projected)) : *projected;
      }
      auto application = std::dynamic_pointer_cast<tf::AppExpr>(formula);
      if(application == nullptr) { return formula; }
      std::vector<Expr> arguments;
      bool changed = false;
      for(const auto &argument: application->arguments()) {
        auto result = remove_quantifiers(argument);
        if(!result) { return std::nullopt; }
        changed |= *result != argument;
        arguments.push_back(std::move(*result));
      }
      if(!changed) { return formula; }
      if(auto operation = std::dynamic_pointer_cast<tf::OpAppExpr>(formula)) {
        return context.apply(*operation->$operator(), std::move(arguments));
      }
      auto function = std::static_pointer_cast<tf::UFAppExpr>(formula);
      return context.apply(function->uf(), std::move(arguments));
    }

    std::optional<Expr> define(const Problem &problem, const Solution &definitions, const Predicate &predicate,
                               const std::vector<std::size_t> &clauses) {
      auto &context = predicate.symbol()->context();
      // For each clause G(x) && Q_1(t_1) && ... => P(h_1(x), ...), construct
      // exists x. G(x) && D_Q1(t_1) && ... && a_1 = h_1(x) && ... .
      // Here a_i are P's canonical parameters, the free inputs of its definition;
      // x are clause-local witnesses to eliminate. The disjunction of these cases
      // describes every tuple forced into P by any of its defining clauses.
      std::vector<Expr> cases;
      for(auto index: clauses) {
        const auto &clause = *problem.assertions()[index].chc();
        std::vector<Expr> conjuncts{clause.guard};
        for(const auto &atom: clause.body) { conjuncts.push_back(instantiate(problem, definitions, atom)); }

        // Give each clause its own fresh witnesses before projection. Distinct
        // variables may have the same printed name, so rename by identity and
        // preserve the scopes of any quantifiers nested inside the guard.
        std::unordered_map<Expr, Expr> renaming;
        std::vector<Expr> variables;
        for(const auto &variable: clause.variables) {
          auto fresh = context.fresh_constant("q", variable->sort());
          renaming.emplace(variable, fresh);
          variables.push_back(std::move(fresh));
        }
        // Rename the whole clause before adding formal parameters. A client
        // may have used one of those exact constants as a local witness.
        auto head = context.substitute_free_constants(clause.head, renaming);
        auto guard = context.substitute_free_constants(context.And(std::move(conjuncts)), std::move(renaming));
        std::vector<Expr> constraints{std::move(guard)};
        const auto &arguments = arguments_of(head);
        // The linking equations retain equalities between repeated arguments.
        for(std::size_t i = 0; i < predicate.parameters().size(); ++i) {
          constraints.push_back(context.eq(predicate.parameters()[i], arguments[i]));
        }
        auto projected = project(context.And(std::move(constraints)), std::move(variables));
        // Omitting a failed case would lose tuples required by its clause. Abandon
        // the entire definition instead, keeping P and its defining clauses.
        if(!projected) { return std::nullopt; }
        cases.push_back(std::move(*projected));
      }
      auto formula = context.simplify(cases.size() == 1 ? std::move(cases.front()) : context.Or(std::move(cases)));
      for(const auto &variable: signatures::free_variables(formula)) {
        if(std::ranges::find(predicate.parameters(), variable) == predicate.parameters().end()) return std::nullopt;
      }
      return formula;
    }

  } // namespace

  //*-- AcyclicPredicateElimination
  Problem AcyclicPredicateElimination::transform(const Problem &problem) {
    _definitions.clear();
    const auto &predicates = problem.predicates();
    const auto &assertions = problem.assertions();
    auto index_of = [&](const Expr &atom) -> std::size_t { return &problem.predicate_of(atom) - predicates.data(); };

    // Build the dependency graph using predicate indices as vertices. A defining clause
    // Q(x) && R(x) => P(x) makes P depend on Q and R; queries do not define predicates.
    // clauses[P] lists all assertions defining P, uses[Q] lists the heads waiting
    // for Q, and pending[P] counts their still-unexpanded premise occurrences.
    // Count repeated occurrences in both pending and uses: Q(x) && Q(y) => P(x)
    // contributes two entries, discharged together when Q's definition is ready.
    std::vector<std::vector<std::size_t>> clauses(predicates.size()); // Defining assertion indices per predicate.
    std::vector<std::vector<std::size_t>> uses(predicates.size());    // Heads depending on each predicate.
    std::vector<std::size_t> pending(predicates.size(), 0);           // Dependencies not yet eliminated.
    for(std::size_t i = 0; i < assertions.size(); ++i) {
      if(!assertions[i].chc()) throw std::invalid_argument("Acyclic predicate elimination requires Horn clauses");
      const auto &clause = *assertions[i].chc();
      if(clause.is_query()) { continue; }
      auto head = index_of(clause.head);
      clauses[head].push_back(i);
      for(const auto &atom: clause.body) {
        ++pending[head];
        uses[index_of(atom)].push_back(head);
      }
    }

    // Start with predicates whose defining clauses have no predicate premises.
    // After eliminating Q, decrement the counters of every head that uses Q.
    // A head becomes ready only when ALL its defining clauses can be expanded.
    // A cycle always has a pending dependency, so recursive predicates remain.
    // A predicate without definitions or with a failed projection also remains;
    // its users stay blocked because their definitions would still mention it.
    std::vector<std::size_t> ready;
    for(std::size_t i = 0; i < predicates.size(); ++i) {
      if(pending[i] == 0 && !clauses[i].empty()) { ready.push_back(i); }
    }
    while(!ready.empty()) {
      auto index = ready.back();
      ready.pop_back();
      auto formula = define(problem, _definitions, predicates[index], clauses[index]);
      if(!formula) { continue; }
      _definitions.emplace(predicates[index].symbol(), std::move(*formula));
      for(auto user: uses[index]) {
        if(--pending[user] == 0) { ready.push_back(user); }
      }
    }
    if(_definitions.empty()) { return problem; }

    std::vector<Predicate> remaining;
    for(const auto &predicate: predicates) {
      if(!_definitions.contains(predicate.symbol())) { remaining.push_back(predicate); }
    }
    Problem::ArgumentSignedness signedness;
    auto retain = [&](const Expr &atom) {
      auto entry = problem.argument_signedness().find(atom);
      if(entry != problem.argument_signedness().end()) signedness.insert(*entry);
    };
    std::vector<Assertion> rewritten;
    for(const auto &assertion: assertions) {
      auto clause = *assertion.chc();
      // The saved definition accounts for every clause with this eliminated head.
      // All other clauses, including queries, must still constrain the solution.
      if(!clause.is_query() && _definitions.contains(problem.predicate_of(clause.head).symbol())) { continue; }
      if(!clause.is_query()) retain(clause.head);
      auto &context = problem.context();
      std::vector<Expr> guards{clause.guard};
      std::vector<Expr> body;
      for(const auto &atom: clause.body) {
        if(_definitions.contains(problem.predicate_of(atom).symbol())) {
          guards.push_back(instantiate(problem, _definitions, atom));
        } else {
          retain(atom);
          body.push_back(atom);
        }
      }
      if(guards.size() == 1) {
        rewritten.push_back(assertion);
        continue;
      }
      // Replacing Q(t) by D_Q(t) moves that premise into the theory guard; premises
      // for surviving predicates stay in body. D_Q may be disjunctive, but contains
      // no synthesis predicates, so the result is still one CHC with the same head.
      clause.guard = context.simplify(context.And(std::move(guards)));
      clause.body = std::move(body);
      signatures::remove_unused_variables(clause);
      rewritten.emplace_back(std::move(clause));
    }
    Problem result(problem.context(), std::move(remaining), std::move(rewritten), std::move(signedness));
    if(problem.preanalysis()) {
      // Exact definitions imply the corresponding certified invariants.
      auto analysis = *problem.preanalysis();
      for(const auto &[symbol, definition]: _definitions) analysis.invariants.erase(symbol);
      result.set_preanalysis(std::move(analysis));
    }
    return result;
  }

  Solution AcyclicPredicateElimination::lift(Solution solution) const {
    // All dependencies have been expanded into theory expressions over the
    // original formal parameters, including closed formulas for nullary heads.
    solution.insert(_definitions.begin(), _definitions.end());
    return solution;
  }

} // namespace tapis::preprocessing
