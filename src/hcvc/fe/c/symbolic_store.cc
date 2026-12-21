//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "symbolic_store.hh"

#include "clang/AST/Decl.h"
#include "hcvc/program/variable.hh"

namespace hcvc::fe::c {

  //*-- SymbolicStore
  SymbolicStore::SymbolicStore(Context &context)
      : _context(&context) {}

  std::vector<Variable *> SymbolicStore::variables() const {
    return _variables;
  }

  Variable *SymbolicStore::variable(const clang::VarDecl *decl) const {
    return _declarations.at(decl);
  }

  Expr SymbolicStore::value(const Variable *variable) const {
    return _bindings.at(variable).symbol;
  }

  Expr SymbolicStore::initialization(const Variable *variable) const {
    return _bindings.at(variable).initial_value;
  }

  Expr SymbolicStore::lookup(const std::string &name) const {
    for(auto it = _variables.rbegin(); it != _variables.rend(); ++it) {
      const auto &binding = _bindings.at(*it);
      if(binding.declaration ? binding.declaration->getName() == name : (*it)->name() == name) {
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
    _bindings.emplace(variable, Binding{decl, VariableConstant::create(variable, 0, *_context), nullptr});
    if(decl) _declarations.emplace(decl, variable);
  }

  void SymbolicStore::initialize(const Variable *variable, const Expr &value) {
    auto &initial = _bindings.at(variable).initial_value;
    if(!initial.get()) initial = value;
  }

  Expr SymbolicStore::advance(const Variable *variable) {
    auto &symbol = _bindings.at(variable).symbol;
    symbol = std::static_pointer_cast<VariableConstant>(symbol)->next();
    return symbol;
  }

  void SymbolicStore::reset_versions() {
    for(auto &[variable, binding]: _bindings) {
      binding.symbol = VariableConstant::create(variable, 0, *_context);
    }
  }

}
