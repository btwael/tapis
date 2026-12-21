//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "decl_compiler.hh"

#include <stdexcept>
#include "clang/AST/Decl.h"
#include "clang/AST/Expr.h"
#include "llvm/ADT/StringExtras.h"
#include "expr_compiler.hh"

namespace hcvc::fe::c {

  //*-- DeclCompiler
  DeclCompiler::DeclCompiler(CompilerSession &session, ExprCompiler &expressions,
                             const std::set<const clang::VarDecl *> &modified)
      : _session(session), _expressions(expressions), _modified(modified) {}

  void DeclCompiler::declare(clang::FunctionDecl *function) {
    std::vector<Parameter *> parameters;
    for(auto decl: function->parameters()) {
      auto type = _session.compile_type(decl->getType());
      bool output = type->is_array() && _modified.count(decl);
      auto parameter = new Parameter(decl->getNameAsString(), type, output, _session.context());
      if(type->is_array()) parameter->carry_size_variable();
      parameters.push_back(parameter);
    }
    Function::create(function->getNameAsString(), std::move(parameters),
                     _session.compile_type(function->getReturnType()), &_session.module());
  }

  Path DeclCompiler::enter(clang::FunctionDecl *decl) {
    auto function = _session.module().get_function(decl->getNameAsString());
    _session.start_function(function);
    Path entry(_session.module());
    auto &store = entry.store();

    // Keep the entry values in the signature, including across nested loops.
    for(unsigned i = 0; i < decl->getNumParams(); i++) {
      auto formal = decl->getParamDecl(i);
      auto parameter = function->parameters()[i];
      if(parameter->is_modified()) {
        store.declare(parameter->entry_value_holder());
      } else {
        store.declare(parameter, _modified.count(formal) ? nullptr : formal);
      }
      if(parameter->type()->is_array()) store.declare(parameter->size_variable());
    }
    for(unsigned i = 0; i < decl->getNumParams(); i++) {
      auto formal = decl->getParamDecl(i);
      if(!_modified.count(formal)) continue;
      auto parameter = function->parameters()[i];
      if(parameter->is_modified()) {
        store.declare(parameter, formal);
        entry.assume(store.value(parameter->entry_value_holder()) == store.value(parameter));
      } else {
        // Reassigning a scalar changes only the callee's local copy.
        auto local = _session.local(parameter->name(), parameter->type());
        store.declare(local, formal);
        entry.assume(store.value(local) == store.value(parameter));
      }
    }
    if(!decl->isMain()) entry.assume(function->precondition_pred());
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
    if(!decl->hasInit()) return paths;

    PathSet result;
    for(auto &path: paths) {
      for(auto &[value, next]: _expressions.compile(decl->getInit(), std::move(path))) {
        next.store().initialize(variable, value);
        next.assume(next.store().value(variable) == value);
        ExprCompiler::mark_data(variable, value);
        result.add(std::move(next));
      }
    }
    return result;
  }

  PathSet DeclCompiler::compile_array(clang::VarDecl *decl, PathSet paths) {
    auto array = decl->getType()->getAsArrayTypeUnsafe();
    auto &context = _session.context();
    auto &types = context.type_manager();
    auto type = types.get_array_type(_session.compile_type(array->getElementType()));
    auto variable = _session.local(decl->getNameAsString(), type);

    // A VLA's size is fixed at declaration. Only immutable bounds can double as size variables.
    if(auto vla = llvm::dyn_cast<clang::VariableArrayType>(array)) {
      if(auto ref = llvm::dyn_cast<clang::DeclRefExpr>(vla->getSizeExpr()->IgnoreParenImpCasts())) {
        auto size = llvm::dyn_cast<clang::VarDecl>(ref->getDecl());
        if(size && !_modified.count(size)) {
          variable->carry_size_variable(paths.front().store().variable(size));
          for(auto &path: paths) path.store().declare(variable, decl);
          return paths;
        }
      }
    }

    variable->carry_size_variable();
    PathSet result;
    auto declare = [&](Path &path, const Expr &size) {
      path.store().declare(variable, decl);
      path.store().declare(variable->size_variable());
      path.assume(path.store().value(variable->size_variable()) == size);
      result.add(std::move(path));
    };
    if(auto vla = llvm::dyn_cast<clang::VariableArrayType>(array)) {
      for(auto &path: paths) {
        for(auto &[size, next]: _expressions.compile(vla->getSizeExpr(), std::move(path))) {
          declare(next, size);
        }
      }
    } else if(auto fixed = llvm::dyn_cast<clang::ConstantArrayType>(array)) {
      auto size = IntegerLiteral::get(llvm::toString(fixed->getSize(), 10, true), types.int_type(), context);
      for(auto &path: paths) declare(path, size);
    } else {
      throw std::invalid_argument("Unsupported array declaration");
    }
    return result;
  }

}
