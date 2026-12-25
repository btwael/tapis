//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "quantified_loop.hh"

#include "clang/AST/Expr.h"
#include "expr_compiler.hh"

namespace tapis::fe::c {

  namespace {

    struct Range {
      clang::VarDecl *index;
      clang::Expr *condition;
    };

    bool references(clang::Expr *expr, const clang::VarDecl *index) {
      auto ref = llvm::dyn_cast<clang::DeclRefExpr>(expr->IgnoreParenImpCasts());
      return ref && ref->getDecl() == index;
    }

    bool contains_index(clang::Stmt *stmt, const clang::VarDecl *index) {
      if(!stmt) return false;
      if(auto ref = llvm::dyn_cast<clang::DeclRefExpr>(stmt)) return ref->getDecl() == index;
      for(auto child: stmt->children()) {
        if(contains_index(child, index)) return true;
      }
      return false;
    }

    // The quantified encoding requires a pure, ascending unit-stride traversal.
    clang::CallExpr *match(clang::Stmt *stmt, std::vector<Range> &ranges, CompilerSession &session) {
      auto &ast = session.ast();
      if(auto block = llvm::dyn_cast<clang::CompoundStmt>(stmt)) {
        return block->size() == 1 ? match(block->body_front(), ranges, session) : nullptr;
      }
      if(auto call = llvm::dyn_cast<clang::CallExpr>(stmt)) {
        auto function = call->getDirectCallee();
        if(!function || call->getNumArgs() != 1 || call->getArg(0)->HasSideEffects(ast)) return nullptr;
        return function->getName() == "assert" || function->getName() == "assume" ? call : nullptr;
      }
      auto loop = llvm::dyn_cast<clang::ForStmt>(stmt);
      if(!loop || !loop->getCond() || !loop->getInc()) return nullptr;
      auto init = llvm::dyn_cast_or_null<clang::DeclStmt>(loop->getInit());
      if(!init || !init->isSingleDecl()) return nullptr;
      auto index = llvm::dyn_cast<clang::VarDecl>(init->getSingleDecl());
      if(!index || !index->getType()->isIntegerType() || !index->hasInit() || index->getInit()->HasSideEffects(ast)) {
        return nullptr;
      }
      // Boolean increments saturate at true and cannot enumerate an integer range.
      if(!session.compile_type(index->getType()).sort->is_int()) return nullptr;
      auto increment = llvm::dyn_cast<clang::UnaryOperator>(loop->getInc()->IgnoreParenImpCasts());
      if(!increment || !increment->isIncrementOp() || !references(increment->getSubExpr(), index)) return nullptr;
      auto condition = llvm::dyn_cast<clang::BinaryOperator>(loop->getCond()->IgnoreParenImpCasts());
      if(!condition || condition->HasSideEffects(ast)) return nullptr;

      auto op = condition->getOpcode();
      bool reversed = op == clang::BO_GT || op == clang::BO_GE;
      if(!reversed && op != clang::BO_LT && op != clang::BO_LE) return nullptr;
      auto lhs = condition->getLHS();
      auto rhs = condition->getRHS();
      if(reversed) std::swap(lhs, rhs);
      if(!references(lhs, index) || contains_index(rhs, index)) return nullptr;

      ranges.push_back({index, condition});
      return match(loop->getBody(), ranges, session);
    }

  } // namespace

  bool compile_quantified_loop(clang::ForStmt *stmt, PathSet &paths, CompilerSession &session,
                               ExprCompiler &expressions) {
    std::vector<Range> ranges;
    auto call = match(stmt, ranges, session);
    if(!call) return false;

    std::vector<Variable *> indices;
    for(const auto &range: ranges) {
      auto index = range.index;
      indices.push_back(session.local(index->getNameAsString(), session.compile_type(index->getType())));
    }

    auto &context = session.context();
    for(auto &path: paths) {
      auto body = path;
      std::vector<Expr> variables, guards;
      for(std::size_t i = 0; i < ranges.size(); i++) {
        auto [index, condition] = ranges[i];
        auto lower = integer_value(expressions.translate(index->getInit(), body));
        body.store().declare(indices[i], index);
        auto symbol = body.store().value(indices[i]);
        variables.push_back(symbol);
        auto guard = conjunction(context, {context.le(lower, symbol), expressions.translate(condition, body)});
        guards.push_back(guard);
        body.assume(guard);
      }

      auto assertion = truth_value(expressions.translate(call->getArg(0), body));
      for(auto it = guards.rbegin(); it != guards.rend(); ++it) { assertion = context.implies(*it, assertion); }
      auto formula = context.forall(std::move(variables), assertion);
      if(call->getDirectCallee()->getName() == "assert") { path.assure(formula, Weakness::assertion_violation); }
      path.assume(formula);
    }
    return true;
  }

} // namespace tapis::fe::c
