//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "compiler_session.hh"

#include "clang/AST/Type.h"

namespace tapis::fe::c {

  //*-- CompilerSession
  CompilerSession::CompilerSession(clang::ASTContext &ast, tf::Context &context, const Options &options)
      : _ast(ast), _context(context), _options(options) {}

  Type CompilerSession::compile_type(clang::QualType type) const {
    if(type->isPointerType()) {
      auto element = compile_type(type->getPointeeType());
      return {_context.SizedArray.sort(element.sort), element.is_unsigned};
    }
    if(type->isBooleanType() || (type->isTypedefNameType() && type.getUnqualifiedType().getAsString() == "bool")) {
      return {_context.Bool.sort()};
    }
    if(type->isVoidType()) return {};
    return {_context.Int.sort(), type->isIntegerType() && !type->isSignedIntegerType()};
  }

  Variable *CompilerSession::parameter(const std::string &name, Type type, bool modified) {
    auto &parameter = _variables.emplace_back(name, type);
    if(modified) {
      parameter.modified = true;
      parameter.entry = &_variables.emplace_back("." + name, type, true);
    }
    return &parameter;
  }

  Signature *CompilerSession::signature(const std::string &name, std::vector<Variable *> parameters,
                                        PredicateKind kind) {
    std::vector<tf::Sort> domain;
    for(auto parameter: parameters) domain.push_back(parameter->type.sort);
    auto symbol = domain.empty() ? _context.Bool.constant(name)
                                 : _context.UF.constant(name, std::move(domain), _context.Bool.sort());
    return &_signatures.emplace_back(std::move(symbol), std::move(parameters), kind);
  }

  void CompilerSession::declare_function(const std::string &name, std::vector<Variable *> parameters,
                                         Type result_type) {
    auto precondition = signature(name + "@pre", parameters, PredicateKind::precondition);
    Variable *result = result_type.sort ? &_variables.emplace_back("!return", result_type, true) : nullptr;

    // Entry values, optional return value, and final values of modified arrays.
    std::vector<Variable *> outputs;
    for(auto parameter: parameters) { outputs.push_back(parameter->modified ? parameter->entry : parameter); }
    if(result) outputs.push_back(result);
    for(auto parameter: parameters) {
      if(parameter->modified) outputs.push_back(parameter);
    }
    auto summary = signature(name + "@summary", std::move(outputs), PredicateKind::summary);
    _functions.emplace(name, Function{std::move(parameters), result, precondition, summary});
  }

  Function *CompilerSession::get_function(const std::string &name) {
    auto it = _functions.find(name);
    return it == _functions.end() ? nullptr : &it->second;
  }

  void CompilerSession::start_function(Function *function) {
    _function = function;
    _names.clear();
    for(auto parameter: function->parameters) _names.emplace(parameter->name, 1);
  }

  Variable *CompilerSession::local(const std::string &name, Type type) {
    auto index = _names[name]++;
    return &_variables.emplace_back(index == 0 ? name : name + "!" + std::to_string(index), std::move(type));
  }

  Signature *CompilerSession::invariant(std::vector<Variable *> parameters) {
    return signature("!inv" + std::to_string(_loops++), std::move(parameters), PredicateKind::invariant);
  }

  Expr CompilerSession::symbol(Variable *variable, unsigned version) {
    auto &versions = _versions[variable];
    while(versions.size() <= version) {
      auto name = variable->name + "@" + std::to_string(versions.size());
      auto symbol = _context.constant(name, variable->type.sort);
      _sources.emplace(symbol, variable);
      versions.push_back(std::move(symbol));
    }
    return versions[version];
  }

  Expr CompilerSession::return_symbol(Type type) {
    auto result = _context.constant("!rtrnd" + std::to_string(_returns++), type.sort);
    if(type.is_unsigned) set_unsigned(result);
    return result;
  }

  Variable *CompilerSession::variable_of(const Expr &symbol) const {
    auto it = _sources.find(symbol);
    return it == _sources.end() ? nullptr : it->second;
  }

  bool CompilerSession::is_unsigned(const Expr &term) const {
    if(!term->sort()->is_int()) return false;
    if(auto variable = variable_of(term)) return variable->type.is_unsigned;
    return _unsigned.contains(term);
  }

  void CompilerSession::set_unsigned(const Expr &term) { _unsigned.insert(term); }

} // namespace tapis::fe::c
