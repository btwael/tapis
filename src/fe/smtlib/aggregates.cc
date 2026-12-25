//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "aggregates.hh"

#include <utility>
#include <variant>
#include "termface/smtlib/printer.hh"

namespace tapis::fe::smtlib {

  namespace tf = termface::core;
  namespace smt = termface::smtlib;

  namespace {

    using Kind = io::AggregateDefinition::Kind;
    using Form = io::AggregateDefinition::Form;

    io::AggregateDefinition recognize(const smt::Command &command, const std::string &name) {
      // Check the complete canonical syntax against the exporter's definition.
      // A similarly named recursive function may have different semantics.
      auto syntax = smt::to_string(command);
      for(auto kind: {Kind::sum, Kind::count}) {
        for(auto form: {Form::prefix, Form::interval}) {
          io::AggregateDefinition definition{kind, form};
          if(name.starts_with(definition.name() + "!") && syntax == definition.definition(name)) { return definition; }
        }
      }
      throw smt::InterpretationError("Unsupported recursive definition", command.span);
    }

  } // namespace

  //*-- Aggregates
  void Aggregates::declare(smt::Interpreter &interpreter, const smt::DeclareFun &declaration,
                           io::AggregateDefinition definition) {
    _declaring = true;
    interpreter.interpret(smt::Command{declaration, declaration.symbol.span});
    _declaring = false;
    auto binding = interpreter.environment().find_function(declaration.symbol.text);
    _functions.emplace(binding->symbol, definition);
  }

  void Aggregates::prepare(smt::Interpreter &interpreter, const smt::Term &term) {
    if(auto app = std::get_if<smt::Application>(&term->value)) {
      const auto &symbol = app->function.identifier.symbol;
      const auto &name = symbol.text;
      // A user declaration or definition with the same spelling takes precedence.
      if((name == "sum" || name == "count") && !interpreter.environment().find_function(name)) {
        smt::Sort integer{{{"Int", false, symbol.span}, {}, symbol.span}, {}, symbol.span};
        smt::Sort array{{{"Array", false, symbol.span}, {}, symbol.span}, {integer, integer}, symbol.span};
        smt::DeclareFun declaration{symbol, {array, integer, integer}, integer};
        if(name == "count") { declaration.arguments.push_back(integer); }
        declare(interpreter, declaration, {name == "sum" ? Kind::sum : Kind::count, Form::interval});
      }
      for(const auto &argument: app->arguments) { prepare(interpreter, argument); }
    } else if(auto binder = std::get_if<smt::Binder>(&term->value)) {
      prepare(interpreter, binder->body);
    } else if(auto let = std::get_if<smt::Let>(&term->value)) {
      for(const auto &binding: let->bindings) { prepare(interpreter, binding.value); }
      prepare(interpreter, let->body);
    } else if(auto annotated = std::get_if<smt::Annotated>(&term->value)) {
      prepare(interpreter, annotated->term);
    }
  }

  void Aggregates::interpret(smt::Interpreter &interpreter, const smt::Command &command) {
    if(auto function = std::get_if<smt::DefineFun>(&command.value)) {
      if(function->recursive) {
        const auto &signature = function->declaration;
        auto definition = recognize(command, signature.symbol.text);
        smt::DeclareFun declaration{signature.symbol, {}, signature.result};
        for(const auto &parameter: signature.parameters) { declaration.arguments.push_back(parameter.sort); }
        declare(interpreter, declaration, definition);
        return;
      }
      prepare(interpreter, function->body);
    } else if(auto constant = std::get_if<smt::DefineConst>(&command.value)) {
      prepare(interpreter, constant->value);
    } else if(auto assertion = std::get_if<smt::Assert>(&command.value)) {
      prepare(interpreter, assertion->term);
    }
    interpreter.interpret(command);
  }

  tf::Expr Aggregates::translate(const tf::Expr &expression) {
    if(_functions.empty() || expression->is_literal() || expression->is_constant()) { return expression; }
    // Let-bound subexpressions can occur in multiple aggregate arguments.
    if(auto it = _translated.find(expression); it != _translated.end()) { return it->second; }
    return _translated.emplace(expression, rewrite(expression)).first->second;
  }

  tf::Expr Aggregates::rewrite(const tf::Expr &expression) {
    auto &context = expression->context();
    if(auto binder = std::dynamic_pointer_cast<tf::QuantifiedExpr>(expression)) {
      auto body = translate(binder->formula());
      if(body == binder->formula()) { return expression; }
      return binder->quantifier() == tf::Quantifier::forall ? context.forall(binder->variables(), body)
                                                            : context.exists(binder->variables(), body);
    }
    auto application = std::dynamic_pointer_cast<tf::AppExpr>(expression);
    if(!application) { return expression; }
    auto args = application->arguments();
    for(auto &argument: args) { argument = translate(argument); }
    auto function = std::dynamic_pointer_cast<tf::UFAppExpr>(expression);
    if(function) {
      auto it = _functions.find(function->uf());
      if(it == _functions.end()) {
        return args == application->arguments() ? expression : context.apply(function->uf(), std::move(args));
      }
      const auto &definition = it->second;
      auto prefix = definition.form == Form::prefix;
      auto lower = prefix ? context.Int.value("0")->expr() : args[1];
      auto target = definition.kind == Kind::count ? args.back() : nullptr;
      return aggregation::Term::make(args[0], lower, args[prefix ? 1 : 2], target);
    }
    if(args == application->arguments()) { return expression; }
    return context.apply(*std::static_pointer_cast<tf::OpAppExpr>(expression)->$operator(), std::move(args));
  }

} // namespace tapis::fe::smtlib
