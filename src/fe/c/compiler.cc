//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "compiler.hh"

#include "clang/AST/ASTContext.h"
#include "decl_compiler.hh"
#include "expr_compiler.hh"
#include "function_analysis.hh"
#include "stmt_compiler.hh"

namespace tapis::fe::c {

  //*-- compile_program()
  Problem compile_program(CompilerSession &session) {
    std::vector<clang::FunctionDecl *> functions;
    for(auto decl: session.ast().getTranslationUnitDecl()->decls()) {
      auto function = llvm::dyn_cast<clang::FunctionDecl>(decl);
      if(function && !function->isImplicit() && function->doesThisDeclarationHaveABody()) {
        functions.push_back(function);
      }
    }

    // Register the signatures before any call, including mutual recursion.
    auto modified = modified_variables(functions);
    ExprCompiler expressions(session);
    DeclCompiler declarations(session, expressions, modified);
    StmtCompiler statements(session, declarations, expressions);
    for(auto function: functions) declarations.declare(function);

    for(auto function: functions) {
      auto entry = declarations.enter(function);
      auto paths = statements.compile(function->getBody(), PathSet(std::move(entry)));
      if(auto result = session.function()->result) {
        for(auto &path: paths) {
          path.store().declare(result);
          if(function->isMain()) {
            auto &context = session.context();
            path.assume(context.eq(path.store().value(result), context.Int.value("0")->expr()));
          }
        }
      }
      paths.emit(session.function()->summary);
    }
    return session.finish();
  }

} // namespace tapis::fe::c
