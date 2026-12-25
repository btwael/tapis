//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "decl_compiler.hh"

#include <stdexcept>
#include <utility>
#include <vector>
#include "clang/AST/Decl.h"
#include "clang/AST/Expr.h"
#include "llvm/ADT/StringExtras.h"
#include "expr_compiler.hh"

namespace tapis::fe::c {

  //*-- DeclCompiler
  DeclCompiler::DeclCompiler(CompilerSession &session, ExprCompiler &expressions,
                             const std::set<const clang::VarDecl *> &modified)
      : _session(session), _expressions(expressions), _modified(modified) {}

  void DeclCompiler::declare(clang::FunctionDecl *function) {
    std::vector<Variable *> parameters;
    for(auto decl: function->parameters()) {
      auto type = _session.compile_type(decl->getType());
      bool output = type.sort->is_sized_array() && _modified.count(decl);
      parameters.push_back(_session.parameter(decl->getNameAsString(), type, output));
    }
    _session.declare_function(function->getNameAsString(), std::move(parameters),
                              _session.compile_type(function->getReturnType()));
  }

  Path DeclCompiler::enter(clang::FunctionDecl *decl) {
    auto function = _session.get_function(decl->getNameAsString());
    _session.start_function(function);
    Path entry(_session);
    auto &store = entry.store();

    // Keep the entry values in the signature, including across nested loops.
    for(unsigned i = 0; i < decl->getNumParams(); i++) {
      auto formal = decl->getParamDecl(i);
      auto parameter = function->parameters[i];
      if(parameter->modified) {
        store.declare(parameter->entry);
      } else {
        store.declare(parameter, _modified.count(formal) ? nullptr : formal);
      }
    }
    for(unsigned i = 0; i < decl->getNumParams(); i++) {
      auto formal = decl->getParamDecl(i);
      if(!_modified.count(formal)) continue;
      auto parameter = function->parameters[i];
      if(parameter->modified) {
        store.declare(parameter, formal);
        entry.assume(_session.context().eq(store.value(parameter->entry), store.value(parameter)));
      } else {
        // Reassigning a scalar changes only the callee's local copy.
        auto local = _session.local(parameter->name, parameter->type);
        store.declare(local, formal);
        entry.assume(_session.context().eq(store.value(local), store.value(parameter)));
      }
    }
    if(!decl->isMain()) entry.assume(function->precondition);
    return entry;
  }

  PathSet DeclCompiler::compile(clang::DeclStmt *stmt, PathSet paths) {
    for(auto decl: stmt->decls()) {
      auto variable = llvm::cast<clang::VarDecl>(decl);
      paths = compile(variable, std::move(paths));
    }
    return paths;
  }

  PathSet DeclCompiler::compile(clang::VarDecl *decl, PathSet paths) {
    if(decl->getType()->isArrayType()) return compile_array(decl, std::move(paths));

    auto variable = _session.local(decl->getNameAsString(), _session.compile_type(decl->getType()));
    for(auto &path: paths) path.store().declare(variable, decl);
    if(!decl->hasInit()) {
      if(variable->type.is_unsigned) _session.register_unsigned_input(variable);
      return paths;
    }

    PathSet result;
    for(auto &path: paths) {
      for(auto &[value, next]: _expressions.compile(decl->getInit(), std::move(path))) {
        next.assume(_session.context().eq(next.store().value(variable), convert_value(value, variable->type.sort)));
        ExprCompiler::mark_data(variable, value);
        result.add(std::move(next));
      }
    }
    return result;
  }

  PathSet DeclCompiler::compile_array(clang::VarDecl *decl, PathSet paths) {
    auto array = decl->getType()->getAsArrayTypeUnsafe();
    auto &context = _session.context();
    auto element = _session.compile_type(array->getElementType());
    Type type{context.SizedArray.sort(element.sort), element.is_unsigned};
    auto variable = _session.local(decl->getNameAsString(), type);

    // A VLA keeps its declaration-time length. Only an immutable bound can be reused across clauses.
    if(auto vla = llvm::dyn_cast<clang::VariableArrayType>(array)) {
      if(auto ref = llvm::dyn_cast<clang::DeclRefExpr>(vla->getSizeExpr()->IgnoreParenImpCasts())) {
        auto size = llvm::dyn_cast<clang::VarDecl>(ref->getDecl());
        if(size && !_modified.count(size) && _session.compile_type(size->getType()).sort->is_int()) {
          variable->bound = paths.front().store().variable(size);
          for(auto &path: paths) path.store().declare(variable, decl);
          return paths;
        }
      }
    }

    PathSet result;
    auto declare = [&](Path &path, const Expr &size) {
      path.store().declare(variable, decl);
      path.assume(context.eq(context.SizedArray.size(path.store().value(variable)), integer_value(size)));
      result.add(std::move(path));
    };
    if(auto vla = llvm::dyn_cast<clang::VariableArrayType>(array)) {
      for(auto &path: paths) {
        for(auto &[size, next]: _expressions.compile(vla->getSizeExpr(), std::move(path))) { declare(next, size); }
      }
    } else if(auto fixed = llvm::dyn_cast<clang::ConstantArrayType>(array)) {
      auto size = context.Int.value(llvm::toString(fixed->getSize(), 10, false))->expr();
      for(auto &path: paths) declare(path, size);
    } else {
      throw std::invalid_argument("Unsupported array declaration");
    }
    return result;
  }

} // namespace tapis::fe::c
