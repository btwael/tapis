//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "compiler.hh"

#include "clang/AST/ASTContext.h"
#include "compiler_session.hh"
#include "decl_compiler.hh"
#include "expr_compiler.hh"
#include "function_analysis.hh"
#include "stmt_compiler.hh"

namespace hcvc::fe::c {

  //*-- Compiler
  Compiler::Compiler(clang::ASTContext &ast, Context &context)
      : _ast(ast), _context(context) {}

  Module *Compiler::compile() {
    auto module = std::make_unique<Module>(_context);
    CompilerSession session(_ast, *module);
    std::vector<clang::FunctionDecl *> functions;
    for(auto decl: _ast.getTranslationUnitDecl()->decls()) {
      auto function = llvm::dyn_cast<clang::FunctionDecl>(decl);
      if(function && !function->isImplicit() && function->doesThisDeclarationHaveABody()) {
        functions.push_back(function);
      }
    }

    // Register all signatures first, including mutually recursive procedures.
    auto modified = modified_variables(functions);
    ExprCompiler expressions(session);
    DeclCompiler declarations(session, expressions, modified);
    StmtCompiler statements(session, declarations, expressions);
    for(auto function: functions) {
      declarations.declare(function);
    }
    for(auto function: functions) {
      auto entry = declarations.enter(function);
      auto paths = statements.compile(function->getBody(), PathSet(std::move(entry)));
      // Falling off the end of main is an implicit return of zero.
      if(auto result = session.function()->return_variable()) {
        for(auto &path: paths) {
          path.store().declare(result);
          if(function->isMain()) {
            path.assume(path.store().value(result) == IntegerLiteral::get("0", result->type(), _context));
          }
        }
      }
      paths.emit(session.function()->summary_pred());
    }

    module->hypergraph().simplify(_context);
    return module.release();
  }

}
