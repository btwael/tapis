//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "apron.hh"

#include <stdexcept>
#include <string>
#include <utility>
#include "apronxx/apronxx.hh"
#include "apronxx/apxx_box.hh"
#include "apronxx/apxx_oct.hh"
#include "apronxx/apxx_polka.hh"

namespace tapis::ai::numeric {

  namespace {

    using Variables = std::vector<apron::var>;
    using State = std::vector<apron::abstract1>;

    Variables variables(const std::string &prefix, std::size_t count) {
      Variables result;
      for(std::size_t i = 0; i < count; ++i) {
        result.emplace_back(prefix + std::to_string(i));
      }
      return result;
    }

    apron::abstract1 abstract_guard(apron::manager &manager, const Rule &rule, const Variables &locals) {
      apron::environment environment(locals, {});
      apron::lincons1_array constraints(environment, rule.guard.size());
      for(std::size_t i = 0; i < rule.guard.size(); ++i) {
        const auto &[form, relation] = rule.guard[i];
        apron::linexpr1 expression(environment);
        // APRON sorts variables internally, independently of our dimension order.
        for(std::size_t j = 0; j < locals.size(); ++j) {
          if(form[j] != 0) {
            expression[locals[j]] = mpq_class(form[j]);
          }
        }
        expression.get_cst() = mpq_class(form.back());
        auto type = relation == Relation::equal ? AP_CONS_EQ :
                    relation == Relation::greater_equal ? AP_CONS_SUPEQ : AP_CONS_SUP;
        constraints.set(i, apron::lincons1(type, expression));
      }
      return apron::abstract1(manager, constraints);
    }

    //*-- Transfer
    /// Build the guard and argument renamings once, before the fixpoint iteration.
    class Transfer {
    public:
      Transfer(apron::manager &manager, const Rule &rule, const std::vector<Variables> &parameters)
          : _locals(variables("v", rule.dimensions)),
            _guard(abstract_guard(manager, rule, _locals)),
            _head(_bind(rule.head, parameters)) {
        for(const auto &atom: rule.body) {
          _body.push_back(_bind(atom, parameters));
        }
      }

      //*- methods

      void apply(apron::manager &manager, const std::vector<Variables> &parameters, State &state) const {
        auto result = _guard;
        for(const auto &[predicate, arguments]: _body) {
          auto known = state[predicate];
          if(!arguments.empty()) {
            known.rename(manager, parameters[predicate], arguments);
          }
          known.change_environment(manager, _guard.get_environment(), false);
          result.meet(manager, known);
        }

        // Project out clause-local dimensions before restoring the formal parameters.
        const auto &[predicate, arguments] = _head;
        result.change_environment(manager, apron::environment(arguments, {}), false);
        if(!arguments.empty()) {
          result.rename(manager, arguments, parameters[predicate]);
        }
        state[predicate].join(manager, result);
      }

    private:
      struct Binding {
        std::size_t predicate;
        Variables arguments;
      };

      Variables _locals;
      apron::abstract1 _guard;
      Binding _head;
      std::vector<Binding> _body;

      //*- methods

      Binding _bind(const Application &atom, const std::vector<Variables> &parameters) const {
        auto first = _locals.begin() + atom.offset;
        return {atom.predicate, Variables(first, first + parameters[atom.predicate].size())};
      }
    };

    Constraint extract_constraint(const apron::lincons1 &constraint, const Variables &parameters) {
      Relation relation;
      switch(constraint.get_constyp()) {
        case AP_CONS_EQ: relation = Relation::equal; break;
        case AP_CONS_SUPEQ: relation = Relation::greater_equal; break;
        case AP_CONS_SUP: relation = Relation::greater; break;
        default: throw std::logic_error("Unsupported APRON constraint");
      }

      auto expression = constraint.get_linexpr();
      std::vector<mpq_class> coefficients;
      for(const auto &parameter: parameters) {
        coefficients.push_back(expression[parameter].get_scalar());
      }
      coefficients.push_back(expression.get_cst().get_scalar());

      // Clear denominators before reconstructing a formula over integers.
      mpz_class denominator = 1;
      for(const auto &coefficient: coefficients) {
        denominator = lcm(denominator, coefficient.get_den());
      }
      LinearForm form;
      for(const auto &coefficient: coefficients) {
        form.push_back(coefficient.get_num() * (denominator / coefficient.get_den()));
      }
      return {std::move(form), relation};
    }

    std::vector<Invariant> run(apron::manager &manager, const Program &program, bool &converged) {
      std::vector<Variables> parameters;
      State state;
      for(auto arity: program.arities) {
        parameters.push_back(variables("p", arity));
        state.emplace_back(manager, apron::environment(parameters.back(), {}), apron::bottom());
      }

      std::vector<Transfer> rules;
      for(const auto &rule: program.rules) {
        if(rule.body.empty()) {
          Transfer(manager, rule, parameters).apply(manager, parameters, state);
        } else {
          rules.emplace_back(manager, rule, parameters);
        }
      }

      converged = false;
      for(std::size_t k = 1; k < program.iterations; ++k) {
        bool widen = k >= 2 * program.iterations / 3;
        State previous;
        if(widen) {
          previous = state;
        }
        for(const auto &rule: rules) {
          rule.apply(manager, parameters, state);
        }
        if(widen) {
          converged = true;
          for(std::size_t i = 0; i < state.size(); ++i) {
            apron::abstract1 widened(manager, state[i].get_environment(), apron::top());
            apron::widening(manager, widened, previous[i], state[i]);
            state[i] = widened;
            if(!state[i].is_leq(manager, previous[i])) {
              converged = false;
            }
          }
          if(converged) {
            break;
          }
        }
      }

      std::vector<Invariant> result;
      for(std::size_t i = 0; i < state.size(); ++i) {
        Invariant invariant{state[i].is_bottom(manager), {}};
        if(!invariant.bottom) {
          auto constraints = state[i].to_lincons_array(manager);
          for(std::size_t j = 0; j < constraints.size(); ++j) {
            invariant.constraints.push_back(extract_constraint(constraints.get(j), parameters[i]));
          }
        }
        result.push_back(std::move(invariant));
      }
      return result;
    }

  }

  std::vector<Invariant> analyze(const Program &program, AbsIntDomain domain, bool &converged) {
    switch(domain) {
      case AbsIntDomain::Box: {
        apron::box_manager manager;
        return run(manager, program, converged);
      }
      case AbsIntDomain::Octagon: {
        apron::oct_manager manager;
        return run(manager, program, converged);
      }
      case AbsIntDomain::Polka: {
        apron::polka_manager manager;
        return run(manager, program, converged);
      }
    }
    throw std::invalid_argument("Unknown abstract interpretation domain");
  }

}
