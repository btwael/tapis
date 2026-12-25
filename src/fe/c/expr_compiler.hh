//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <string>
#include <utility>
#include <vector>
#include "compiler_session.hh"
#include "path_set.hh"

namespace clang {
  class Expr;
  class BinaryOperator;
  class CallExpr;
  class ConditionalOperator;
  class UnaryOperator;
  class ArraySubscriptExpr;
} // namespace clang

namespace tapis::fe::c {

  Expr conjunction(tf::Context &context, std::vector<Expr> terms);

  /// Convert a C condition to a logical formula.
  Expr truth_value(const Expr &value);

  /// Promote a logical result to a C integer, mapping false to 0 and true to 1.
  Expr integer_value(const Expr &value);

  /// Apply the destination type of a C initializer, assignment, parameter or return.
  Expr convert_value(const Expr &value, const tf::Sort &target);

  /// Resolve the operators shared by C expressions and string specifications.
  Expr apply_operator(tf::Context &context, const std::string &name, std::vector<Expr> arguments);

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

    /// Evaluate a pure expression, guarding any bounds checks by its execution condition.
    Expr translate(clang::Expr *expr, Path path, const Expr &guard = {});

    PathSet execute(clang::Expr *expr, PathSet paths);

    std::pair<PathSet, PathSet> split(clang::Expr *condition, PathSet paths);

    static void mark_data(Variable *variable, const Expr &value);

  private:
    CompilerSession &_session;
    tf::Context &_context;

    //*- methods

    Evaluations compile(clang::BinaryOperator *expr, Path path);

    Evaluations compile(clang::UnaryOperator *expr, Path path);

    Evaluations compile(clang::CallExpr *expr, Path path);

    Evaluations compile(clang::ConditionalOperator *expr, Path path);

    Evaluations compile(clang::ArraySubscriptExpr *expr, Path path);

    Evaluations assign(clang::Expr *lhs, clang::Expr *rhs, Path path);

    Expr call(clang::CallExpr *expr, const std::vector<Expr> &arguments, Path &path);

    void check_index(const Path &path, Variable *variable, const Expr &index, bool write) const;
  };

} // namespace tapis::fe::c
