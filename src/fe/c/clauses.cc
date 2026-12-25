//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "compiler_session.hh"

#include <map>
#include <utility>

namespace tapis::fe::c {

  //*-- Clause generation
  void CompilerSession::emit(const std::vector<Expr> &body, Expr guard, Expr head) {
    // All SSA versions of a C declaration have the same size, including a
    // modified parameter and its entry value. Named immutable bounds remain
    // ordinary scalar arguments. Other arrays use the first size in the clause.
    std::unordered_set<Expr> seen;
    std::unordered_map<Variable *, Expr> lengths;
    std::vector<Expr> constraints;
    auto bind = [&](const Expr &array) {
      if(!seen.insert(array).second || !array->sort()->is_sized_array()) return;
      auto variable = variable_of(array);
      if(!variable) return;
      auto size = _context.SizedArray.size(array);
      if(variable->bound) {
        constraints.push_back(_context.eq(size, symbol(variable->bound, 0)));
      } else {
        auto key = variable->entry ? variable->entry : variable;
        auto [it, first] = lengths.emplace(key, size);
        if(!first) constraints.push_back(_context.eq(size, it->second));
      }
    };

    // Prefer a predicate argument as the representative, then bind arrays
    // occurring only in local computations or quantified specifications.
    std::map<std::string, Expr> variables;
    auto collect = [&](const Expr &term) {
      for(const auto &symbol: _context.free_variables(term)) {
        auto constant = std::static_pointer_cast<tf::Constant>(symbol);
        variables.emplace(constant->name(), symbol);
      }
    };
    auto collect_atom = [&](const Expr &atom) {
      for(const auto &argument: arguments_of(atom)) {
        bind(argument);
        collect(argument);
      }
    };
    for(const auto &atom: body) collect_atom(atom);
    collect_atom(head);
    collect(guard);
    for(const auto &[name, symbol]: variables) {
      // An unsigned input used only in the guard has no predicate argument
      // to carry its nonnegativity constraint into verification.
      if(!seen.contains(symbol) && _unsigned_inputs.contains(symbol)) {
        constraints.push_back(_context.ge(symbol, _context.Int.value("0")->expr()));
      }
      bind(symbol);
    }

    if(!constraints.empty() && !guard->sy_equals(_context.Bool.False())) {
      for(const auto &constraint: constraints) collect(constraint);
      if(!guard->sy_equals(_context.Bool.True())) constraints.push_back(guard);
      guard = constraints.size() == 1 ? constraints.front() : _context.And(std::move(constraints));
    }

    // This is a one-to-one copy with unchanged names and sorts. Syntactic
    // substitution keeps the original quantifier names while giving each
    // clause its own SSA constants, even for paths with a common prefix.
    CHCClause clause;
    std::unordered_map<Expr, Expr> locals;
    for(const auto &[name, variable]: variables) {
      auto local = _context.constant(name, variable->sort());
      locals.emplace(variable, local);
      clause.variables.push_back(std::move(local));
    }
    auto local_atom = [&](const Expr &atom) {
      auto local = _context.substitute(atom, locals);
      const auto &arguments = arguments_of(atom);
      if(!arguments.empty()) {
        std::vector<bool> flags;
        for(const auto &argument: arguments) flags.push_back(is_unsigned(argument));
        _signedness.emplace(local, std::move(flags));
      }
      return local;
    };
    clause.guard = _context.substitute(guard, locals);
    for(const auto &atom: body) clause.body.push_back(local_atom(atom));
    clause.head = local_atom(head);
    _assertions.emplace_back(std::move(clause));
  }

  Problem CompilerSession::finish() {
    // Source-data annotations can be discovered after a signature is used.
    std::vector<Predicate> predicates;
    for(const auto &signature: _signatures) {
      std::vector<ParameterInfo> info;
      for(auto variable: signature.parameters) {
        bool is_unsigned = variable->type.sort->is_int() && variable->type.is_unsigned;
        info.push_back({variable->name, is_unsigned, variable->is_shadow, variable->is_data});
      }
      predicates.emplace_back(signature.symbol, std::move(info), signature.kind);
    }
    return Problem(_context, std::move(predicates), std::move(_assertions), std::move(_signedness));
  }

} // namespace tapis::fe::c
