//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <set>
#include "compiler_session.hh"
#include "path_set.hh"

namespace clang {
  class DeclStmt;
  class FunctionDecl;
  class VarDecl;
} // namespace clang

namespace tapis::fe::c {

  class ExprCompiler;

  //*-- DeclCompiler
  class DeclCompiler {
  public:
    DeclCompiler(CompilerSession &session, ExprCompiler &expressions, const std::set<const clang::VarDecl *> &modified);

    //*- methods

    void declare(clang::FunctionDecl *function);

    Path enter(clang::FunctionDecl *function);

    PathSet compile(clang::DeclStmt *stmt, PathSet paths);

  private:
    CompilerSession &_session;
    ExprCompiler &_expressions;
    const std::set<const clang::VarDecl *> &_modified;

    //*- methods

    PathSet compile(clang::VarDecl *decl, PathSet paths);

    PathSet compile_array(clang::VarDecl *decl, PathSet paths);
  };

} // namespace tapis::fe::c
