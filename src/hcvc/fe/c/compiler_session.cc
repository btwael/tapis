//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "compiler_session.hh"

#include "clang/AST/Type.h"

namespace hcvc::fe::c {

  //*-- CompilerSession
  CompilerSession::CompilerSession(clang::ASTContext &ast, Module &module)
      : _ast(ast), _module(module) {}

  void CompilerSession::start_function(Function *function) {
    _function = function;
    _names.clear();
    for(auto parameter: function->parameters()) {
      _names.emplace(parameter->name(), 1);
    }
  }

  const Type *CompilerSession::compile_type(clang::QualType type) const {
    auto &types = context().type_manager();
    if(type->isPointerType()) {
      return types.get_array_type(compile_type(type->getPointeeType()));
    }
    if(type->isBooleanType() || (type->isTypedefNameType() && type.getAsString() == "bool")) {
      return types.bool_type();
    }
    if(type->isVoidType()) return types.void_type();
    if(type->isIntegerType() && !type->isSignedIntegerType()) return types.uint_type();
    return types.int_type();
  }

  Variable *CompilerSession::local(const std::string &name, const Type *type) {
    // Distinct declarations can still occur together in the same Horn clause after leaving a block.
    auto index = _names[name]++;
    return Variable::create(index == 0 ? name : name + "!" + std::to_string(index), type, context());
  }

  InvariantPredicate *CompilerSession::invariant(std::vector<Variable *> parameters) {
    return InvariantPredicate::create(_function, "!inv" + std::to_string(_loops++), std::move(parameters));
  }

  Expr CompilerSession::return_symbol(const Type *type) {
    return Constant::create("!rtrnd" + std::to_string(_returns++), type, context());
  }

}
