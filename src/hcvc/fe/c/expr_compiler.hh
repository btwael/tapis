//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "compiler_session.hh"
#include "path_set.hh"

namespace clang {
  class Expr;
  class BinaryOperator;
  class CallExpr;
  class UnaryOperator;
  class ArraySubscriptExpr;
}

namespace hcvc::fe::c {

  //*-- ExprCompiler
  class ExprCompiler {
  public:
    explicit ExprCompiler(CompilerSession &session);

    struct Evaluation {
      Expr value;
      Path path;
    };

    using Evaluations = std::vector<Evaluation>;

    //*- methods

    Evaluations compile(clang::Expr *expr, Path path);

    /// Evaluate a side-effect-free expression in a quantified specification.
    Expr translate(clang::Expr *expr, const Path &path);

    PathSet execute(clang::Expr *expr, PathSet paths);

    std::pair<PathSet, PathSet> split(clang::Expr *condition, PathSet paths);

    static void mark_data(const Variable *variable, const Expr &value);

  private:
    CompilerSession &_session;
    Context &_context;

    //*- methods

    Evaluations compile(clang::BinaryOperator *expr, Path path);

    Evaluations compile(clang::UnaryOperator *expr, Path path);

    Evaluations compile(clang::CallExpr *expr, Path path);

    Evaluations compile(clang::ArraySubscriptExpr *expr, Path path);

    Evaluations assign(clang::Expr *lhs, clang::Expr *rhs, Path path);

    Expr call(clang::CallExpr *expr, const std::vector<Expr> &arguments, Path &path);

    void check_index(const Path &path, const Variable *variable, const Expr &index, bool write) const;
  };

}
