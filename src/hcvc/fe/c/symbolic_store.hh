//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <unordered_map>
#include <vector>
#include "hcvc/logic/term.hh"

namespace clang {
  class VarDecl;
}

namespace hcvc::fe::c {

  //*-- SymbolicStore
  /// Bindings of the declarations visible on a single path, in declaration order.
  class SymbolicStore {
  public:
    explicit SymbolicStore(Context &context);

    //*- properties

    std::size_t depth() const {
      return _scopes.size();
    }

    std::vector<Variable *> variables() const;

    bool contains(const clang::VarDecl *decl) const {
      return _declarations.count(decl) != 0;
    }

    Variable *variable(const clang::VarDecl *decl) const;

    Expr value(const Variable *variable) const;

    Expr initialization(const Variable *variable) const;

    /// String specifications have no Clang declaration to look up.
    Expr lookup(const std::string &name) const;

    //*- methods

    void enter_scope();

    void leave_scope();

    void declare(Variable *variable, const clang::VarDecl *decl = nullptr);

    void initialize(const Variable *variable, const Expr &value);

    Expr advance(const Variable *variable);

    void reset_versions();

  private:
    struct Binding {
      const clang::VarDecl *declaration;
      Expr symbol;
      Expr initial_value;
    };

    Context *_context;
    std::vector<std::size_t> _scopes;
    std::vector<Variable *> _variables;
    std::unordered_map<const Variable *, Binding> _bindings;
    std::unordered_map<const clang::VarDecl *, Variable *> _declarations;
  };

}
