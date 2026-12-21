//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <map>
#include "hcvc/module.hh"

namespace clang {
  class ASTContext;
  class QualType;
}

namespace hcvc::fe::c {

  //*-- CompilerSession
  /// Shared translation state. Symbolic bindings and constraints belong to individual paths.
  class CompilerSession {
  public:
    CompilerSession(clang::ASTContext &ast, Module &module);

    //*- properties

    clang::ASTContext &ast() const {
      return _ast;
    }

    Module &module() const {
      return _module;
    }

    Context &context() const {
      return _module.context();
    }

    Function *function() const {
      return _function;
    }

    //*- methods

    void start_function(Function *function);

    const Type *compile_type(clang::QualType type) const;

    Variable *local(const std::string &name, const Type *type);

    InvariantPredicate *invariant(std::vector<Variable *> parameters);

    Expr return_symbol(const Type *type);

  private:
    clang::ASTContext &_ast;
    Module &_module;
    Function *_function = nullptr;
    std::map<std::string, unsigned> _names;
    unsigned _loops = 0;
    unsigned _returns = 0;
  };

}
