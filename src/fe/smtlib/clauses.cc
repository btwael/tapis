//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "clauses.hh"

#include <unordered_set>
#include <utility>
#include "../../variables.hh"

namespace tapis::fe::smtlib {

  namespace tf = termface::core;
  namespace smt = termface::smtlib;

  namespace {

    using Parameters = std::unordered_map<tf::Expr, std::vector<ParameterInfo>>;

    // SMT-LIB declarations give only sorts. Use the first variable at each
    // position for array filters, dropping the SSA version in C exports.
    std::string parameter_name(const tf::Expr &argument) {
      auto variable = std::dynamic_pointer_cast<tf::Constant>(argument);
      if(!variable) { return {}; }
      auto name = variable->name();
      auto version = name.rfind('@');
      if(version != std::string::npos && version + 1 < name.size() &&
         name.find_first_not_of("0123456789", version + 1) == std::string::npos) {
        name.resize(version);
      }
      return name;
    }

    void complete_names(std::vector<ParameterInfo> &parameters) {
      std::unordered_set<std::string> used;
      for(auto &parameter: parameters) {
        if(!used.insert(parameter.name).second) { parameter.name.clear(); }
      }
      for(std::size_t i = 0; i < parameters.size(); ++i) {
        auto &name = parameters[i].name;
        if(!name.empty()) { continue; }
        name = "arg" + std::to_string(i);
        while(!used.insert(name).second) { name += "_"; }
      }
    }

    //*-- ClauseBuilder
    class ClauseBuilder {
    public:
      ClauseBuilder(Parameters &parameters, const smt::SourceSpan &span) : _parameters(parameters), _span(span) {
        for(const auto &[symbol, info]: parameters) {
          _names.insert(std::static_pointer_cast<tf::Constant>(symbol)->name());
        }
      }

      //*- methods

      CHCClause build(const tf::Expr &formula) {
        auto &context = formula->context();
        visit(formula, true);
        if(!_clause.head) { _clause.head = context.Bool.False(); }
        _clause.guard = _guards.empty() ? context.Bool.True() : context.And(std::move(_guards));
        return std::move(_clause);
      }

    private:
      Parameters &_parameters;
      const smt::SourceSpan &_span;
      CHCClause _clause;
      std::vector<tf::Expr> _guards;
      std::unordered_set<std::string> _names;

      //*- methods

      // The teacher opens a clause with free constants. Bindings from
      // different scopes must still denote distinct variables in that query.
      tf::Expr open(const tf::QuantifiedExpr &binder) {
        std::unordered_map<tf::Expr, tf::Expr> substitutions;
        for(const auto &variable: binder.variables()) {
          const auto &name = std::static_pointer_cast<tf::Constant>(variable)->name();
          auto local = variable;
          if(!_names.insert(name).second) {
            local = binder.context().fresh_constant(name, variable->sort());
            substitutions.emplace(variable, local);
          }
          _clause.variables.push_back(local);
        }
        if(substitutions.empty()) { return binder.formula(); }
        return binder.context().substitute_free_constants(binder.formula(), std::move(substitutions));
      }

      bool theory(const tf::Expr &term) const {
        for(const auto &symbol: symbols::free_variables(term)) {
          if(_parameters.contains(symbol)) { return false; }
        }
        return true;
      }

      bool atom(const tf::Expr &term) {
        auto application = std::dynamic_pointer_cast<tf::UFAppExpr>(term);
        auto it = _parameters.find(application ? application->uf() : term);
        if(it == _parameters.end()) { return false; }
        const auto &arguments = arguments_of(term);
        for(std::size_t i = 0; i < arguments.size(); ++i) {
          if(!theory(arguments[i])) { throw smt::InterpretationError("Nested predicate argument", _span); }
          auto &name = it->second[i].name;
          if(name.empty()) { name = parameter_name(arguments[i]); }
        }
        return true;
      }

      // Each positive literal belongs to the conclusion, each negative
      // literal to the premise. Preserve repeated occurrences in the body.
      void visit(const tf::Expr &term, bool positive) {
        auto &context = term->context();
        const auto &ops = context.Bool.operators;
        if(auto binder = std::dynamic_pointer_cast<tf::QuantifiedExpr>(term)) {
          if(binder->quantifier() == (positive ? tf::Quantifier::forall : tf::Quantifier::exists)) {
            return visit(open(*binder), positive);
          }
        }
        if(auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(term)) {
          const auto &args = app->arguments();
          auto op = app->$operator();
          if(op == ops.Not.get()) {
            // Keep quantified assertion guards intact for attribute extraction.
            if(!positive && theory(term)) {
              _guards.push_back(term);
              return;
            }
            return visit(args.front(), !positive);
          }
          if(positive && op == ops.implies.get()) {
            visit(args.front(), false);
            return visit(args.back(), true);
          }
          if(op == (positive ? ops.Or.get() : ops.And.get())) {
            for(const auto &argument: args) { visit(argument, positive); }
            return;
          }
        }
        if(atom(term)) {
          if(!positive) {
            _clause.body.push_back(term);
          } else if(_clause.head) {
            throw smt::InterpretationError("Multiple positive predicates in a Horn clause", _span);
          } else {
            _clause.head = term;
          }
          return;
        }

        // A theory conclusion C is equivalent to adding !C to the guard.
        if(!theory(term)) { throw smt::InterpretationError("Predicate nested in a theory term", _span); }
        if(term->sy_equals(context.Bool.value(!positive)->expr())) { return; }
        _guards.push_back(positive ? context.Not(term) : term);
      }
    };

  } // namespace

  //*-- make_problem()
  Problem make_problem(tf::Context &context, const std::vector<tf::Expr> &symbols,
                       const std::vector<smt::Assertion> &assertions) {
    Parameters parameters;
    for(const auto &symbol: symbols) {
      auto function = std::dynamic_pointer_cast<tf::UFSort>(symbol->sort());
      parameters[symbol].resize(function ? function->domain().size() : 0);
    }
    std::vector<Assertion> clauses;
    for(const auto &assertion: assertions) {
      clauses.emplace_back(ClauseBuilder(parameters, assertion.syntax->span).build(assertion.formula));
    }
    std::vector<Predicate> predicates;
    for(const auto &symbol: symbols) {
      auto &info = parameters.at(symbol);
      complete_names(info);
      predicates.emplace_back(symbol, std::move(info));
    }
    return Problem(context, std::move(predicates), std::move(clauses));
  }

} // namespace tapis::fe::smtlib
