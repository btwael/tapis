//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "symbolic_store.hh"

#include "clang/AST/Decl.h"

namespace tapis::fe::c {

  //*-- SymbolicStore
  SymbolicStore::SymbolicStore(CompilerSession &session)
      : _session(&session) {}

  std::vector<Variable *> SymbolicStore::variables() const {
    return _variables;
  }

  Variable *SymbolicStore::variable(const clang::VarDecl *decl) const {
    return _declarations.at(decl);
  }

  Expr SymbolicStore::value(Variable *variable) const {
    return _bindings.at(variable).symbol;
  }

  Expr SymbolicStore::lookup(const std::string &name) const {
    for(auto it = _variables.rbegin(); it != _variables.rend(); ++it) {
      const auto &binding = _bindings.at(*it);
      if(binding.declaration ? binding.declaration->getName() == name : (*it)->name == name) {
        return binding.symbol;
      }
    }
    return nullptr;
  }

  void SymbolicStore::enter_scope() {
    _scopes.push_back(_variables.size());
  }

  void SymbolicStore::leave_scope() {
    while(_variables.size() > _scopes.back()) {
      auto variable = _variables.back();
      _declarations.erase(_bindings.at(variable).declaration);
      _bindings.erase(variable);
      _variables.pop_back();
    }
    _scopes.pop_back();
  }

  void SymbolicStore::declare(Variable *variable, const clang::VarDecl *decl) {
    _variables.push_back(variable);
    _bindings.emplace(variable, Binding{decl, _session->symbol(variable, 0)});
    if(decl) _declarations.emplace(decl, variable);
  }

  Expr SymbolicStore::advance(Variable *variable) {
    auto &binding = _bindings.at(variable);
    binding.symbol = _session->symbol(variable, ++binding.version);
    return binding.symbol;
  }

  void SymbolicStore::reset_versions() {
    for(auto &[variable, binding]: _bindings) {
      binding.version = 0;
      binding.symbol = _session->symbol(variable, 0);
    }
  }

}
