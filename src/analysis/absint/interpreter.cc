//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/analysis/absint/interpreter.hh"

#include <iostream>
#include <stdexcept>
#include <utility>
#include "tapis/analysis/absint/domain.hh"
#include "tapis/analysis/absint/invariants.hh"
#include "termface/solvers/z3/solver.hh"

namespace tapis::analysis::absint {

  namespace tf = termface::core;

  namespace {

    using Dimensions = std::unordered_map<tf::Expr, Variables>;
    using States = std::unordered_map<tf::Expr, AbstractDomain::Value>;

    Variables dimensions(const Predicate &predicate, const AbstractDomain &domain) {
      Variables parameters;
      for(std::size_t i = 0; i < predicate.parameters().size(); ++i) {
        const auto &parameter = predicate.parameters()[i];
        // An ordinary scalar can be an index. An explicitly data-only integer
        // is omitted. SizedArray parameters are observed through their lengths.
        if(parameter->sort()->is_int() && !is_index_candidate(predicate.parameter_buckets()[i])) continue;
        parameters.insert(parameter);
      }
      return domain.select(parameters);
    }

    //*-- Transfer
    /// Normalize and abstract the guard once, before the fixpoint iteration.
    class Transfer {
    public:
      Transfer(const Problem &problem, const CHCClause &clause, const Solution &known, const Dimensions &dimensions,
               const AbstractDomain &domain)
          : _domain(domain) {
        auto &context = problem.context();

        // Separate clause variables from canonical parameters and nested
        // binders, even when the input uses the same printed identifier.
        AbstractDomain::Renaming locals;
        for(const auto &variable: clause.variables) {
          auto local = context.fresh_constant("!ai.local", variable->sort());
          _variables.insert(local);
          locals.emplace(variable, std::move(local));
        }
        std::vector<tf::Expr> conditions{context.substitute_free_constants(clause.guard, locals)};

        // Use a distinct dimension per argument occurrence, including P(x,x),
        // P(x+1) and repeated applications in nonlinear clauses.
        auto bind = [&](const tf::Expr &atom, bool head) {
          const auto &predicate = problem.predicate_of(atom);
          const auto &selected = dimensions.at(predicate.symbol());
          const auto &arguments = arguments_of(atom);
          Binding binding{predicate.symbol(), {}};
          for(std::size_t i = 0; i < arguments.size(); ++i) {
            const auto &parameter = predicate.parameters()[i];
            if(!selected.contains(parameter)) continue;
            auto actual = context.substitute_free_constants(arguments[i], locals);
            auto fresh = context.fresh_constant("!ai.argument", parameter->sort());
            conditions.push_back(context.eq(fresh, actual));
            _variables.insert(fresh);
            if(head) {
              _arguments.insert(fresh);
              binding.renaming.emplace(fresh, parameter);
            } else {
              binding.renaming.emplace(parameter, fresh);
            }
          }
          return binding;
        };
        for(const auto &atom: clause.body) {
          if(!known.empty()) {
            auto invariant = instantiate(problem, known, atom);
            conditions.push_back(context.substitute_free_constants(invariant, locals));
          }
          _body.push_back(bind(atom, false));
        }
        _head = bind(clause.head, true);
        _variables = domain.select(_variables);
        auto guard = conditions.size() == 1 ? conditions.front() : context.And(std::move(conditions));
        _guard = domain.abstract_formula(guard, _variables);
      }

      //*- methods

      void apply(States &states) const {
        // Meet all premises in the common clause space before forgetting
        // locals and restoring the head's canonical parameter names.
        const auto *image = _guard.get();
        AbstractDomain::Value combined;
        for(const auto &atom: _body) {
          auto state = _domain.rename(*states.at(atom.symbol), atom.renaming);
          state = _domain.project(*state, _variables);
          combined = _domain.meet(*image, *state);
          image = combined.get();
        }
        auto projected = _domain.project(*image, _arguments);
        auto renamed = _domain.rename(*projected, _head.renaming);
        auto &target = states.at(_head.symbol);
        target = _domain.join(*target, *renamed);
      }

    private:
      struct Binding {
        tf::Expr symbol;
        AbstractDomain::Renaming renaming;
      };

      const AbstractDomain &_domain;
      Variables _variables;
      AbstractDomain::Value _guard;
      std::vector<Binding> _body;
      Binding _head;
      Variables _arguments;
    };

    struct Proposal {
      Solution invariants;
      bool converged = false;
      bool exact = true;
    };

    Proposal propose(const Problem &problem, const Solution &known, const AbstractDomain &domain) {
      Dimensions parameters;
      States states;
      for(const auto &predicate: problem.predicates()) {
        auto &selected = parameters[predicate.symbol()];
        selected = dimensions(predicate, domain);
        states.emplace(predicate.symbol(), domain.bottom(selected));
      }

      std::vector<Transfer> rules;
      for(const auto &assertion: problem.assertions()) {
        const auto &clause = *assertion.chc();
        if(clause.is_query()) continue;
        Transfer transfer(problem, clause, known, parameters, domain);
        if(clause.is_fact()) {
          transfer.apply(states);
        } else {
          rules.push_back(std::move(transfer));
        }
      }

      Proposal result;
      result.converged = rules.empty();
      auto maximum = get_options().absint.iterations;
      if(maximum == 0) maximum = 2 * problem.assertions().size();
      for(std::size_t iteration = 1; !result.converged && iteration < maximum; ++iteration) {
        States next;
        for(const auto &predicate: problem.predicates()) {
          const auto &symbol = predicate.symbol();
          next.emplace(symbol, domain.project(*states.at(symbol), parameters.at(symbol)));
        }
        // Later rules in a sweep see the images of earlier rules.
        for(const auto &rule: rules) rule.apply(next);
        result.converged = true;
        for(const auto &predicate: problem.predicates()) {
          const auto &previous = states.at(predicate.symbol());
          auto &updated = next.at(predicate.symbol());
          if(iteration >= 2 * maximum / 3) updated = domain.widen(*previous, *updated);
          if(!domain.leq(*updated, *previous)) result.converged = false;
        }
        states = std::move(next);
      }

      // A projection that loses even one constraint can destroy inductiveness
      // of the other conjuncts. Require exact export of every predicate.
      for(const auto &predicate: problem.predicates()) {
        auto exported = domain.to_formula(*states.at(predicate.symbol()));
        result.exact &= exported.exact;
        result.invariants.emplace(predicate.symbol(), std::move(exported.formula));
      }
      return result;
    }

  } // namespace

  //*-- AbstractInterpreter
  AbstractInterpreter::AbstractInterpreter(AbsIntDomain domain) : _domain(domain) {}

  void AbstractInterpreter::run(Problem &problem) const {
    for(const auto &assertion: problem.assertions()) {
      if(!assertion.chc()) throw std::invalid_argument("Abstract interpretation requires CHCs");
    }

    auto &context = problem.context();
    Solution known;
    if(problem.preanalysis() && problem.preanalysis()->certified) known = problem.preanalysis()->invariants;
    Proposal proposal;
    try {
      auto domain = make_domain(_domain, context);
      proposal = propose(problem, known, *domain);
    } catch(const std::runtime_error &) {
      // A backend failure leaves only the previously established facts.
    }

    Preanalysis result;
    result.converged = proposal.converged;
    if(proposal.converged && proposal.exact) {
      result.invariants = std::move(proposal.invariants);
      // Transfer assumed these facts at body atoms, so they must also be
      // included in the certified interpretation of the head predicates.
      for(const auto &[symbol, invariant]: known) {
        auto &body = result.invariants.at(symbol);
        body = context.simplify(context.And(invariant, body));
      }
    } else {
      termface::solvers::z3::Solver solver(context);
      solver.set_timeout(get_options().absint.timeout_ms);
      result.invariants = filter_candidates(problem, proposal.invariants, known, solver);
    }
    result.certified = true;
#ifndef NDEBUG
    for(const auto &predicate: problem.predicates()) {
      auto invariant = result.invariants.at(predicate.symbol());
      std::cout << "ai " << predicate.name() << ": " << context.to_string(invariant) << "\n";
    }
#endif
    problem.set_preanalysis(std::move(result));
  }

} // namespace tapis::analysis::absint
