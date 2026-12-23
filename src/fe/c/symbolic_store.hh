//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <unordered_map>
#include <vector>
#include "compiler_session.hh"

namespace clang {
  class VarDecl;
}

namespace tapis::fe::c {

  //*-- SymbolicStore
  /// Bindings of the declarations visible on a single path, in declaration order.
  class SymbolicStore {
  public:
    explicit SymbolicStore(CompilerSession &session);

    //*- properties

    std::size_t depth() const { return _scopes.size(); }

    std::vector<Variable *> variables() const;

    Variable *variable(const clang::VarDecl *decl) const;

    Expr value(Variable *variable) const;

    /// String specifications have no Clang declaration to look up.
    Expr lookup(const std::string &name) const;

    //*- methods

    void enter_scope();

    void leave_scope();

    void declare(Variable *variable, const clang::VarDecl *decl = nullptr);

    Expr advance(Variable *variable);

    void reset_versions();

  private:
    struct Binding {
      const clang::VarDecl *declaration;
      Expr symbol;
      unsigned version = 0;
    };

    CompilerSession *_session;
    std::vector<std::size_t> _scopes;
    std::vector<Variable *> _variables;
    std::unordered_map<Variable *, Binding> _bindings;
    std::unordered_map<const clang::VarDecl *, Variable *> _declarations;
  };

} // namespace tapis::fe::c
