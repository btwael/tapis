//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "path.hh"

#include "expr_compiler.hh"

namespace tapis::fe::c {

  namespace {

    Expr apply_predicate(const Signature *predicate, const std::vector<Expr> &arguments) {
      auto &symbol = predicate->symbol;
      return arguments.empty() ? symbol : symbol->context().apply(symbol, arguments);
    }

  } // namespace

  //*-- Path
  Path::Path(CompilerSession &session) : _session(&session), _store(session) {}

  std::vector<Expr> Path::arguments(const Signature *predicate) const {
    std::vector<Expr> result;
    result.reserve(predicate->parameters.size());
    for(auto variable: predicate->parameters) { result.push_back(_store.value(variable)); }
    return result;
  }

  void Path::assume(const Expr &condition) { _constraints.push_back(condition); }

  void Path::assume(Signature *predicate) { assume(predicate, arguments(predicate)); }

  void Path::assume(Signature *predicate, const std::vector<Expr> &arguments) {
    _predicates.push_back(apply_predicate(predicate, arguments));
  }

  void Path::emit(Signature *predicate) const { emit(predicate, arguments(predicate)); }

  void Path::emit(Signature *predicate, const std::vector<Expr> &arguments) const {
    _session->emit(_predicates, conjunction(_session->context(), _constraints), apply_predicate(predicate, arguments));
  }

  void Path::assure(const Expr &condition, Weakness weakness) const {
    if(!_session->options().weaknesses.contains(weakness)) return;

    auto &context = _session->context();
    auto constraints = _constraints;
    constraints.push_back(context.Not(condition));
    _session->emit(_predicates, conjunction(context, std::move(constraints)), context.Bool.False());
  }

  void Path::start_at(Signature *invariant) {
    _store.reset_versions();
    _predicates.clear();
    _constraints.clear();
    assume(invariant);
  }

} // namespace tapis::fe::c
