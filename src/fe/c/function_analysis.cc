//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "function_analysis.hh"

#include <map>
#include "clang/AST/Decl.h"
#include "clang/AST/Expr.h"

namespace tapis::fe::c {

  namespace {

    const clang::VarDecl *referenced_variable(const clang::Expr *expr) {
      auto ref = llvm::dyn_cast<clang::DeclRefExpr>(expr->IgnoreParenImpCasts());
      return ref ? llvm::dyn_cast<clang::VarDecl>(ref->getDecl()) : nullptr;
    }

    const clang::VarDecl *written_variable(const clang::Stmt *stmt) {
      const clang::Expr *target = nullptr;
      if(auto binary = llvm::dyn_cast<clang::BinaryOperator>(stmt)) {
        if(binary->getOpcode() == clang::BO_Assign) target = binary->getLHS();
      } else if(auto unary = llvm::dyn_cast<clang::UnaryOperator>(stmt)) {
        if(unary->isIncrementDecrementOp()) target = unary->getSubExpr();
      }
      if(!target) return nullptr;
      if(auto element = llvm::dyn_cast<clang::ArraySubscriptExpr>(target->IgnoreParenImpCasts())) {
        target = element->getBase();
      }
      return referenced_variable(target);
    }

  } // namespace

  std::set<const clang::VarDecl *> modified_variables(const std::vector<clang::FunctionDecl *> &functions) {
    std::vector<const clang::VarDecl *> pending;
    std::multimap<const clang::VarDecl *, const clang::VarDecl *> callers;
    for(auto function: functions) {
      std::vector<const clang::Stmt *> stack = {function->getBody()};
      while(!stack.empty()) {
        auto stmt = stack.back();
        stack.pop_back();
        if(!stmt) continue;
        for(auto child: stmt->children()) stack.push_back(child);
        if(auto variable = written_variable(stmt)) pending.push_back(variable);

        auto call = llvm::dyn_cast<clang::CallExpr>(stmt);
        if(!call || !call->getDirectCallee()) continue;
        auto callee = call->getDirectCallee()->getDefinition();
        if(!callee) continue;
        for(unsigned i = 0; i < callee->getNumParams() && i < call->getNumArgs(); i++) {
          auto formal = callee->getParamDecl(i);
          if(!formal->getType()->isPointerType()) continue;
          if(auto actual = referenced_variable(call->getArg(i))) callers.emplace(formal, actual);
        }
      }
    }

    // Propagate writes back through array arguments, including mutually recursive calls.
    std::set<const clang::VarDecl *> modified;
    while(!pending.empty()) {
      auto variable = pending.back();
      pending.pop_back();
      if(!modified.insert(variable).second) continue;
      auto [it, end] = callers.equal_range(variable);
      for(; it != end; ++it) pending.push_back(it->second);
    }
    return modified;
  }

} // namespace tapis::fe::c
