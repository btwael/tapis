//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "stmt_compiler.hh"

#include <tuple>
#include "clang/AST/Expr.h"
#include "decl_compiler.hh"
#include "expr_compiler.hh"
#include "quantified_loop.hh"

namespace tapis::fe::c {

  //*-- StmtCompiler
  StmtCompiler::StmtCompiler(CompilerSession &session, DeclCompiler &declarations, ExprCompiler &expressions)
      : _session(session), _declarations(declarations), _expressions(expressions) {}

  PathSet StmtCompiler::compile(clang::Stmt *stmt, PathSet paths) {
    if(!stmt || paths.empty() || llvm::isa<clang::NullStmt>(stmt)) return paths;
    if(auto block = llvm::dyn_cast<clang::CompoundStmt>(stmt)) return compile(block, std::move(paths));
    if(auto decl = llvm::dyn_cast<clang::DeclStmt>(stmt)) return _declarations.compile(decl, std::move(paths));
    if(auto branch = llvm::dyn_cast<clang::IfStmt>(stmt)) return compile(branch, std::move(paths));
    if(auto result = llvm::dyn_cast<clang::ReturnStmt>(stmt)) return compile(result, std::move(paths));
    if(auto for_stmt = llvm::dyn_cast<clang::ForStmt>(stmt)) return compile(for_stmt, std::move(paths));
    if(auto while_stmt = llvm::dyn_cast<clang::WhileStmt>(stmt)) {
      return loop(while_stmt->getCond(), while_stmt->getBody(), nullptr, std::move(paths));
    }
    if(auto do_stmt = llvm::dyn_cast<clang::DoStmt>(stmt)) {
      return loop(do_stmt->getCond(), do_stmt->getBody(), nullptr, std::move(paths), TestPosition::after_body);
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
    throw UnsupportedConstruct(std::string("Unhandled statement: ") + stmt->getStmtClassName());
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
    if(auto result = function->result) {
      for(auto &path: paths) {
        for(auto &[value, next]: _expressions.compile(stmt->getRetValue(), std::move(path))) {
          if(auto variable = _session.variable_of(value); variable && variable->is_data) result->is_data = true;
          next.store().declare(result);
          next.assume(_session.context().eq(next.store().value(result), convert_value(value, result->type.sort)));
          next.emit(function->summary);
        }
      }
    } else {
      paths.emit(function->summary);
    }
    return {};
  }

  PathSet StmtCompiler::compile(clang::ForStmt *stmt, PathSet paths) {
    if(_session.options().quantify_for_assert && compile_quantified_loop(stmt, paths, _session, _expressions)) {
      return paths;
    }

    paths.enter_scope();
    paths = compile(stmt->getInit(), std::move(paths));
    paths = loop(stmt->getCond(), stmt->getBody(), stmt->getInc(), std::move(paths));
    paths.leave_scope();
    return paths;
  }

  PathSet StmtCompiler::loop(clang::Expr *condition, clang::Stmt *body, clang::Expr *increment, PathSet paths,
                             TestPosition test) {
    // All incoming paths establish the same invariant, with one ordered parameter list.
    auto invariant = _session.invariant(paths.front().store().variables());
    paths.emit(invariant);

    // Translate the iteration once from the invariant, independently of its predecessors.
    auto head = std::move(paths.front());
    head.start_at(invariant);
    auto depth = head.store().depth();
    PathSet iteration(std::move(head));
    PathSet exits;
    if(condition && test == TestPosition::before_body) {
      std::tie(iteration, exits) = _expressions.split(condition, std::move(iteration));
    }

    _loops.push_back({depth, std::move(exits)});
    iteration = compile(body, std::move(iteration));
    if(test == TestPosition::after_body) {
      std::tie(iteration, exits) = _expressions.split(condition, std::move(iteration));
      _loops.back().exits.extend(std::move(exits));
    }
    if(increment) iteration = _expressions.execute(increment, std::move(iteration));
    iteration.emit(invariant);

    auto result = std::move(_loops.back().exits);
    _loops.pop_back();
    return result;
  }

} // namespace tapis::fe::c
