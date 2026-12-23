//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "hcvc/logic/termface.hh"

#include <stdexcept>
#include <utility>
#include "hcvc/context.hh"

namespace hcvc {

  namespace tf = termface::core;

  //*-- Termface
  Termface::Termface(tf::Context &context, BinderNames names, Arrays arrays)
      : _context(context),
        _names(names),
        _arrays(arrays) {}

  tf::Sort Termface::sort(const Type *type) const {
    if(type->is_bool()) {
      return _context.Bool.sort();
    }
    if(type->is_int()) {
      return _context.Int.sort();
    }
    if(auto array = dynamic_cast<const ArrayType *>(type)) {
      if(_arrays == Arrays::sized) {
        return _context.SizedArray.sort(sort(array->element_type()));
      }
      return _context.Array.sort(_context.Int.sort(), sort(array->element_type()));
    }
    throw std::invalid_argument("Unsupported HCVC type");
  }

  static tf::Expr apply_operator(tf::Context &context, const std::string &name, std::vector<tf::Expr> args) {
    if(name == "[]" && args.at(0)->sort()->is_sized_array()) {
      if(args.size() == 3) {
        return context.SizedArray.store(args[0], args[1], args[2]);
      }
      auto sort = std::static_pointer_cast<tf::SizedArraySort>(args[0]->sort());
      auto fallback = sort->element()->is_bool() ? context.Bool.False() : context.Int.value("0")->expr();
      return context.SizedArray.select(args[0], args.at(1), fallback);
    }
    if(name == "[]" && args.size() == 2) {
      return context.select(args[0], args[1]);
    }
    if(name == "[]" && args.size() == 3) {
      return context.store(args[0], args[1], args[2]);
    }
    if(name == "=") {
      return context.eq(std::move(args));
    }
    if(name == "-" && args.size() == 1) {
      return context.neg(args[0]);
    }
    if(name == "/" && args.size() == 2) {
      return context.div(args[0], args[1]);
    }

    const auto &b = context.Bool.operators;
    const auto &i = context.Int.operators;
    for(auto op: {b.Not.get(), b.And.get(), b.Or.get(), b.Xor.get(), b.implies.get(), b.ite.get(), b.distinct.get(),
                  i.add.get(), i.sub.get(), i.mul.get(), i.mod.get(), i.lt.get(), i.le.get(), i.gt.get(), i.ge.get()}) {
      if(name == op->name()) {
        return context.apply(*op, std::move(args));
      }
    }
    throw std::invalid_argument("Unsupported HCVC operator: " + name);
  }

  std::vector<tf::Expr> Termface::free_constants() const {
    std::vector<tf::Expr> result;
    result.reserve(_symbols.size());
    for(const auto &[name, binding]: _symbols) {
      result.push_back(binding.symbol);
    }
    return result;
  }

  std::vector<std::shared_ptr<VariableConstant>> Termface::free_arrays() const {
    std::vector<std::shared_ptr<VariableConstant>> arrays;
    for(const auto &[name, binding]: _symbols) {
      if(binding.symbol->sort()->is_sized_array()) {
        if(auto variable = std::dynamic_pointer_cast<VariableConstant>(binding.variable)) {
          arrays.push_back(variable);
        }
      }
    }
    return arrays;
  }

  tf::Expr Termface::encode(const Expr &expr) {
    return _encode(expr, {});
  }

  tf::Expr Termface::_encode(const Expr &expr, const std::vector<Binding> &scope) {
    if(auto constant = std::dynamic_pointer_cast<Constant>(expr)) {
      // Reuse the exact Termface binder, even when HCVC recreated the SSA constant.
      for(auto it = scope.rbegin(); it != scope.rend(); ++it) {
        if(it->variable.get() == constant.get()) {
          return it->symbol;
        }
      }
      for(auto it = scope.rbegin(); it != scope.rend(); ++it) {
        if(it->variable->name() == constant->name() && it->variable->type() == constant->type()) {
          return it->symbol;
        }
      }
      auto existing = _symbols.find(constant->name());
      if(existing != _symbols.end()) {
        const auto &binding = existing->second;
        if(binding.variable->type() != constant->type() && !binding.symbol->sort()->equals(sort(constant->type()))) {
          throw std::invalid_argument("Conflicting HCVC types for " + constant->name());
        }
        return binding.symbol;
      }
      auto value = _context.constant(constant->name(), sort(constant->type()));
      _symbols.emplace(constant->name(), Binding{constant, value});
      return value;
    }
    if(auto boolean = std::dynamic_pointer_cast<BooleanLiteral>(expr)) {
      return boolean->value() ? _context.Bool.True() : _context.Bool.False();
    }
    if(auto integer = std::dynamic_pointer_cast<IntegerLiteral>(expr)) {
      return _context.Int.value(integer->value())->expr();
    }
    if(auto array = std::dynamic_pointer_cast<ArrayLiteral>(expr)) {
      auto type = dynamic_cast<const ArrayType *>(array->type());
      if(!type || (!type->element_type()->is_bool() && !type->element_type()->is_int())) {
        throw std::invalid_argument("Expected a Boolean or integer HCVC array literal");
      }
      if(_arrays == Arrays::sized) {
        std::vector<tf::Value> elements;
        for(const auto &value: array->values()) {
          auto literal = std::dynamic_pointer_cast<tf::Literal>(_encode(value, scope));
          if(!literal) {
            throw std::invalid_argument("Expected a concrete array element");
          }
          elements.push_back(literal->value());
        }
        return _context.SizedArray.value(sort(type->element_type()), std::move(elements))->expr();
      }
      auto zero = type->element_type()->is_bool() ? _context.Bool.False() : _context.Int.value("0")->expr();
      auto result = _context.Array.constant(_context.Int.sort(), zero);
      for(std::size_t i = 0; i < array->values().size(); ++i) {
        auto index = _context.Int.value(std::to_string(i))->expr();
        result = _context.store(result, index, _encode(array->values()[i], scope));
      }
      return result;
    }
    if(auto application = std::dynamic_pointer_cast<OperatorApplication>(expr)) {
      std::vector<tf::Expr> args;
      args.reserve(application->arguments().size());
      for(const auto &argument: application->arguments()) {
        args.push_back(_encode(argument, scope));
      }
      return apply_operator(_context, application->operat0r()->name(), std::move(args));
    }
    if(auto quantified = std::dynamic_pointer_cast<QuantifiedFormula>(expr)) {
      auto nested = scope;
      std::vector<tf::Expr> variables;
      for(const auto &variable: quantified->quantifiers()) {
        auto constant = std::dynamic_pointer_cast<Constant>(variable);
        if(constant.get() == nullptr) {
          throw std::invalid_argument("Expected an HCVC constant as a quantifier variable");
        }
        auto type = sort(constant->type());
        auto bound = _names == BinderNames::source ? _context.constant(constant->name(), type)
                                                   : _context.fresh_constant(constant->name(), type);
        nested.push_back({constant, bound});
        variables.push_back(bound);
      }
      auto body = _encode(quantified->formula(), nested);
      if(variables.empty()) {
        return body;
      }
      if(quantified->quantifier_kind() == Quantifier::ForAll) {
        return _context.forall(std::move(variables), body);
      }
      return _context.exists(std::move(variables), body);
    }
    throw std::invalid_argument("Expected an HCVC expression with predicates already instantiated");
  }

  Expr Termface::decode(const tf::Expr &expr, Context &context) {
    // Recover the original HCVC variables, including their SSA indices, after QE.
    if(auto constant = std::dynamic_pointer_cast<tf::Constant>(expr)) {
      return _symbols.at(constant->name()).variable;
    }
    if(auto literal = std::dynamic_pointer_cast<tf::Literal>(expr)) {
      if(auto boolean = std::dynamic_pointer_cast<tf::BoolValue>(literal->value())) {
        return boolean->value() ? context.get_true() : context.get_false();
      }
      if(auto integer = std::dynamic_pointer_cast<tf::IntValue>(literal->value())) {
        return IntegerLiteral::get(integer->value(), context.type_manager().int_type(), context);
      }
    }
    if(auto application = std::dynamic_pointer_cast<tf::OpAppExpr>(expr)) {
      std::vector<Expr> args;
      args.reserve(application->arguments().size());
      for(const auto &argument: application->arguments()) {
        args.push_back(decode(argument, context));
      }
      auto name = application->$operator()->name();
      if(name == "div") {
        name = "/";
      } else if(name == "select" || name == "store") {
        name = "[]";
      }
      if(auto result = context.apply(name, args)) {
        return result;
      }
    }
    throw std::invalid_argument("Unsupported Termface expression after quantifier elimination");
  }

}
