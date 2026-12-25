//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <vector>
#include "compiler_session.hh"
#include "path_set.hh"

namespace clang {
  class Stmt;
  class CompoundStmt;
  class Expr;
  class IfStmt;
  class ForStmt;
  class ReturnStmt;
} // namespace clang

namespace tapis::fe::c {

  class DeclCompiler;
  class ExprCompiler;

  //*-- StmtCompiler
  class StmtCompiler {
  public:
    StmtCompiler(CompilerSession &session, DeclCompiler &declarations, ExprCompiler &expressions);

    //*- methods

    /// Return precisely the paths reaching the following statement.
    PathSet compile(clang::Stmt *stmt, PathSet paths);

  private:
    enum class TestPosition { before_body, after_body };

    struct Loop {
      std::size_t scope_depth;
      PathSet exits;
    };

    CompilerSession &_session;
    DeclCompiler &_declarations;
    ExprCompiler &_expressions;
    std::vector<Loop> _loops;

    //*- methods

    PathSet compile(clang::CompoundStmt *stmt, PathSet paths);

    PathSet compile(clang::IfStmt *stmt, PathSet paths);

    PathSet compile(clang::ForStmt *stmt, PathSet paths);

    PathSet compile(clang::ReturnStmt *stmt, PathSet paths);

    PathSet loop(clang::Expr *condition, clang::Stmt *body, clang::Expr *increment, PathSet paths,
                 TestPosition test = TestPosition::before_body);
  };

} // namespace tapis::fe::c
