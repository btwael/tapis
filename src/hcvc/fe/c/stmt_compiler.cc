//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "stmt_compiler.hh"

#include <cstdlib>
#include <iostream>
#include <tuple>
#include "clang/AST/Expr.h"
#include "tapis/engines/options.hh"
#include "decl_compiler.hh"
#include "expr_compiler.hh"
#include "quantified_loop.hh"

namespace hcvc::fe::c {

  //*-- StmtCompiler
  StmtCompiler::StmtCompiler(CompilerSession &session, DeclCompiler &declarations, ExprCompiler &expressions)
      : _session(session), _declarations(declarations), _expressions(expressions) {}

  PathSet StmtCompiler::compile(clang::Stmt *stmt, PathSet paths) {
    if(!stmt || paths.empty()) return paths;
    if(auto block = llvm::dyn_cast<clang::CompoundStmt>(stmt)) return compile(block, std::move(paths));
    if(auto decl = llvm::dyn_cast<clang::DeclStmt>(stmt)) return _declarations.compile(decl, std::move(paths));
    if(auto branch = llvm::dyn_cast<clang::IfStmt>(stmt)) return compile(branch, std::move(paths));
    if(auto result = llvm::dyn_cast<clang::ReturnStmt>(stmt)) return compile(result, std::move(paths));
    if(auto for_stmt = llvm::dyn_cast<clang::ForStmt>(stmt)) return compile(for_stmt, std::move(paths));
    if(auto while_stmt = llvm::dyn_cast<clang::WhileStmt>(stmt)) {
      return loop(while_stmt->getCond(), while_stmt->getBody(), nullptr, std::move(paths));
    }
    if(llvm::isa<clang::BreakStmt>(stmt)) {
      auto &loop = _loops.back();
      for(auto &path: paths) {
        while(path.store().depth() > loop.scope_depth) path.store().leave_scope();
      }
      loop.exits.extend(std::move(paths));
      return {};
    }
    if(auto expr = llvm::dyn_cast<clang::Expr>(stmt)) return _expressions.execute(expr, std::move(paths));
    stmt->dump();
    std::cerr << "Unhandled statement: " << stmt->getStmtClassName() << "\n";
    std::exit(10);
  }

  PathSet StmtCompiler::compile(clang::CompoundStmt *stmt, PathSet paths) {
    paths.enter_scope();
    for(auto statement: stmt->body()) {
      if(paths.empty()) break;
      paths = compile(statement, std::move(paths));
    }
    paths.leave_scope();
    return paths;
  }

  PathSet StmtCompiler::compile(clang::IfStmt *stmt, PathSet paths) {
    auto [positive, negative] = _expressions.split(stmt->getCond(), std::move(paths));
    auto result = compile(stmt->getThen(), std::move(positive));
    result.extend(compile(stmt->getElse(), std::move(negative)));
    return result;
  }

  PathSet StmtCompiler::compile(clang::ReturnStmt *stmt, PathSet paths) {
    auto function = _session.function();
    if(auto result = function->return_variable()) {
      for(auto &path: paths) {
        for(auto &[value, next]: _expressions.compile(stmt->getRetValue(), std::move(path))) {
          auto symbol = std::dynamic_pointer_cast<VariableConstant>(value);
          if(symbol && symbol->variable()->is_data()) result->set_is_data();
          next.store().declare(result);
          next.assume(next.store().value(result) == value);
          next.emit(function->summary_pred());
        }
      }
    } else {
      paths.emit(function->summary_pred());
    }
    return {};
  }

  PathSet StmtCompiler::compile(clang::ForStmt *stmt, PathSet paths) {
    if(tapis::get_options().chc_quantify_for_assert && compile_quantified_loop(stmt, paths, _session, _expressions)) {
      return paths;
    }

    paths.enter_scope();
    paths = compile(stmt->getInit(), std::move(paths));
    paths = loop(stmt->getCond(), stmt->getBody(), stmt->getInc(), std::move(paths));
    paths.leave_scope();
    return paths;
  }

  PathSet StmtCompiler::loop(clang::Expr *condition, clang::Stmt *body, clang::Expr *increment, PathSet paths) {
    // All incoming paths establish the same invariant, with one ordered parameter list.
    auto invariant = _session.invariant(paths.front().store().variables());
    paths.emit(invariant);
    for(const auto &path: paths) {
      mark_segments(invariant, path.store(), increment, true);
      mark_segments(invariant, path.store(), body, false);
    }

    // Translate the iteration once from the invariant, independently of its predecessors.
    auto head = std::move(paths.front());
    head.start_at(invariant);
    auto depth = head.store().depth();
    PathSet iteration(std::move(head));
    PathSet exits;
    if(condition) std::tie(iteration, exits) = _expressions.split(condition, std::move(iteration));

    _loops.push_back({depth, std::move(exits)});
    iteration = compile(body, std::move(iteration));
    if(increment) iteration = _expressions.execute(increment, std::move(iteration));
    iteration.emit(invariant);

    auto result = std::move(_loops.back().exits);
    _loops.pop_back();
    return result;
  }

  void StmtCompiler::mark_segments(InvariantPredicate *invariant, const SymbolicStore &store, clang::Stmt *stmt,
                                   bool increment) {
    if(!stmt || llvm::isa<clang::WhileStmt, clang::ForStmt>(stmt)) return;
    if(auto unary = llvm::dyn_cast<clang::UnaryOperator>(stmt)) {
      if(unary->getOpcode() == clang::UO_PostInc || unary->getOpcode() == clang::UO_PostDec) {
        auto ref = llvm::dyn_cast<clang::DeclRefExpr>(unary->getSubExpr()->IgnoreParenImpCasts());
        auto decl = ref ? llvm::dyn_cast<clang::VarDecl>(ref->getDecl()) : nullptr;
        if(!store.contains(decl)) return;
        auto variable = store.variable(decl);
        invariant->add_segment_variable(variable);
        if(auto initial = store.initialization(variable); increment && initial.get()) {
          for(auto dependency: get_variables(initial)) invariant->add_segment_variable(dependency);
        }
      }
    }
    for(auto child: stmt->children()) mark_segments(invariant, store, child, increment);
  }

}
