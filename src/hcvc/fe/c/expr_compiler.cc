//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "expr_compiler.hh"

#include <cassert>
#include <cstdlib>
#include <iostream>
#include "clang/AST/Expr.h"
#include "llvm/ADT/StringExtras.h"
#include "spec_parser.hh"

namespace hcvc::fe::c {

  namespace {

    [[noreturn]] void unsupported(const clang::Expr *expr) {
      expr->dump();
      std::cerr << "Unhandled expression: " << expr->getStmtClassName() << "\n";
      std::exit(10);
    }

    ExprCompiler::Evaluations single(Expr value, Path path) {
      ExprCompiler::Evaluations results;
      results.push_back({std::move(value), std::move(path)});
      return results;
    }

    Variable *variable_of(const clang::Expr *expr, const Path &path) {
      auto ref = llvm::dyn_cast<clang::DeclRefExpr>(expr->IgnoreParenImpCasts());
      if(!ref || !llvm::isa<clang::VarDecl>(ref->getDecl())) unsupported(expr);
      return path.store().variable(llvm::cast<clang::VarDecl>(ref->getDecl()));
    }

    const Variable *variable_of(const Expr &expr) {
      auto symbol = std::dynamic_pointer_cast<VariableConstant>(expr);
      return symbol ? symbol->variable() : nullptr;
    }

  }

  //*-- ExprCompiler
  ExprCompiler::ExprCompiler(CompilerSession &session)
      : _session(session), _context(session.context()) {}

  ExprCompiler::Evaluations ExprCompiler::compile(clang::Expr *expr, Path path) {
    expr = expr->IgnoreParenImpCasts();
    if(auto ref = llvm::dyn_cast<clang::DeclRefExpr>(expr)) {
      auto name = ref->getDecl()->getName();
      if(name == "false") return single(_context.get_false(), std::move(path));
      if(name == "true") return single(_context.get_true(), std::move(path));
      auto value = path.store().value(variable_of(ref, path));
      return single(value, std::move(path));
    }
    if(auto literal = llvm::dyn_cast<clang::IntegerLiteral>(expr)) {
      auto type = _session.compile_type(literal->getType());
      auto value = llvm::toString(literal->getValue(), 10, true);
      return single(IntegerLiteral::get(value, type, _context), std::move(path));
    }
    if(auto array = llvm::dyn_cast<clang::ArraySubscriptExpr>(expr)) return compile(array, std::move(path));
    if(auto unary = llvm::dyn_cast<clang::UnaryOperator>(expr)) return compile(unary, std::move(path));
    if(auto binary = llvm::dyn_cast<clang::BinaryOperator>(expr)) return compile(binary, std::move(path));
    if(auto call = llvm::dyn_cast<clang::CallExpr>(expr)) return compile(call, std::move(path));
    unsupported(expr);
  }

  Expr ExprCompiler::translate(clang::Expr *expr, const Path &path) {
    auto results = compile(expr, path);
    assert(results.size() == 1);
    return results.front().value;
  }

  PathSet ExprCompiler::execute(clang::Expr *expr, PathSet paths) {
    PathSet result;
    for(auto &path: paths) {
      for(auto &evaluation: compile(expr, std::move(path))) {
        result.add(std::move(evaluation.path));
      }
    }
    return result;
  }

  std::pair<PathSet, PathSet> ExprCompiler::split(clang::Expr *condition, PathSet paths) {
    PathSet positive, negative;
    for(auto &path: paths) {
      for(auto &[guard, next]: compile(condition, std::move(path))) {
        if(is_true(guard)) {
          positive.add(std::move(next));
        } else if(is_false(guard)) {
          negative.add(std::move(next));
        } else {
          auto other = next;
          next.assume(guard);
          other.assume(!guard);
          positive.add(std::move(next));
          negative.add(std::move(other));
        }
      }
    }
    return {std::move(positive), std::move(negative)};
  }

  void ExprCompiler::mark_data(const Variable *variable, const Expr &value) {
    auto app = std::dynamic_pointer_cast<OperatorApplication>(value);
    if(variable && app && app->operat0r()->name() == "[]") variable->set_is_data();
  }

  void ExprCompiler::check_index(const Path &path, const Variable *variable, const Expr &index, bool write) const {
    auto size = path.store().value(variable->size_variable());
    auto zero = IntegerLiteral::get("0", size->type(), _context);
    path.assure(_context.apply(">=", {index, zero}),
                write ? Weakness::buffer_under_write : Weakness::buffer_under_read);
    path.assure(_context.apply("<", {index, size}), write ? Weakness::buffer_over_write : Weakness::buffer_over_read);
  }

  ExprCompiler::Evaluations ExprCompiler::compile(clang::ArraySubscriptExpr *expr, Path path) {
    auto array = variable_of(expr->getBase(), path);
    auto results = compile(expr->getIdx(), std::move(path));
    for(auto &[index, next]: results) {
      check_index(next, array, index, false);
      index = _context.apply("[]", {next.store().value(array), index});
    }
    return results;
  }

  ExprCompiler::Evaluations ExprCompiler::assign(clang::Expr *lhs, clang::Expr *rhs, Path path) {
    lhs = lhs->IgnoreParenImpCasts();
    Evaluations results;
    for(auto &[value, next]: compile(rhs, std::move(path))) {
      if(auto element = llvm::dyn_cast<clang::ArraySubscriptExpr>(lhs)) {
        auto array = variable_of(element->getBase(), next);
        for(auto &[index, updated]: compile(element->getIdx(), std::move(next))) {
          check_index(updated, array, index, true);
          auto previous = updated.store().value(array);
          auto symbol = updated.store().advance(array);
          updated.assume(symbol == _context.apply("[]", {previous, index, value}));
          // The assignment expression evaluates to the element stored.
          results.push_back({value, std::move(updated)});
        }
      } else {
        auto variable = variable_of(lhs, next);
        next.store().initialize(variable, value);
        auto symbol = next.store().advance(variable);
        next.assume(symbol == value);
        mark_data(variable, value);
        results.push_back({symbol, std::move(next)});
      }
    }
    return results;
  }

  ExprCompiler::Evaluations ExprCompiler::compile(clang::BinaryOperator *expr, Path path) {
    if(expr->getOpcode() == clang::BO_Assign) return assign(expr->getLHS(), expr->getRHS(), std::move(path));

    std::string op = expr->getOpcodeStr().str();
    if(op == "==") op = "=";
    if(op == "&&") op = "and";
    if(op == "||") op = "or";
    if(op == "%") op = "mod";

    Evaluations results;
    for(auto &[left, next]: compile(expr->getLHS(), std::move(path))) {
      // Keep pure formulas compact. Side effects on the right occur only on the evaluating path.
      if((op == "and" || op == "or") && expr->getRHS()->HasSideEffects(_session.ast())) {
        auto guard = op == "and" ? left : !left;
        auto skipped = next;
        skipped.assume(!guard);
        results.push_back({op == "and" ? _context.get_false() : _context.get_true(), std::move(skipped)});
        next.assume(guard);
        for(auto &right: compile(expr->getRHS(), std::move(next))) results.push_back(std::move(right));
        continue;
      }

      for(auto &[right, updated]: compile(expr->getRHS(), std::move(next))) {
        mark_data(variable_of(left), right);
        mark_data(variable_of(right), left);
        auto value = op == "!=" ? !(left == right) : _context.apply(op, {left, right});
        if(!value.get()) unsupported(expr);
        results.push_back({value, std::move(updated)});
      }
    }
    return results;
  }

  ExprCompiler::Evaluations ExprCompiler::compile(clang::UnaryOperator *expr, Path path) {
    if(expr->isIncrementDecrementOp()) {
      auto variable = variable_of(expr->getSubExpr(), path);
      auto previous = path.store().value(variable);
      auto next = path.store().advance(variable);
      auto one = IntegerLiteral::get("1", variable->type(), _context);
      path.assume(next == (expr->isIncrementOp() ? previous + one : previous - one));
      return single(expr->isPostfix() ? previous : next, std::move(path));
    }

    auto results = compile(expr->getSubExpr(), std::move(path));
    for(auto &result: results) {
      if(expr->getOpcode() == clang::UO_LNot) {
        result.value = !result.value;
      } else if(expr->getOpcode() == clang::UO_Minus) {
        result.value = -result.value;
      } else {
        unsupported(expr);
      }
    }
    return results;
  }

  ExprCompiler::Evaluations ExprCompiler::compile(clang::CallExpr *expr, Path path) {
    auto callee = expr->getDirectCallee();
    if(!callee) {
      std::cerr << "Error: Indirect function calls are not supported.\n";
      std::exit(1);
    }
    auto name = callee->getName();
    if(name == "assert_exp" || name == "assume_exp") {
      auto arg = expr->getNumArgs() ? expr->getArg(0)->IgnoreImplicit() : nullptr;
      auto literal = llvm::dyn_cast_or_null<clang::StringLiteral>(arg);
      if(!literal) {
        std::cerr << "Error: " << name.str() << " expects a string literal argument.\n";
        std::exit(1);
      }
      auto formula = parse_specification(literal->getString().str(), path.store(), _context);
      if(name == "assert_exp") path.assure(formula, Weakness::assertion_violation);
      path.assume(formula);
      return single(_context.get_false(), std::move(path));
    }

    struct Arguments {
      std::vector<Expr> values;
      Path path;
    };
    std::vector<Arguments> inputs;
    inputs.push_back({{}, std::move(path)});
    for(auto arg: expr->arguments()) {
      std::vector<Arguments> outputs;
      for(auto &input: inputs) {
        for(auto &[value, next]: compile(arg, std::move(input.path))) {
          outputs.push_back({input.values, std::move(next)});
          outputs.back().values.push_back(value);
        }
      }
      inputs = std::move(outputs);
    }

    Evaluations results;
    for(auto &input: inputs) {
      auto value = call(expr, input.values, input.path);
      results.push_back({value, std::move(input.path)});
    }
    return results;
  }

  Expr ExprCompiler::call(clang::CallExpr *expr, const std::vector<Expr> &arguments, Path &path) {
    auto name = expr->getDirectCallee()->getName();
    if(name == "assert" || name == "assume") {
      if(name == "assert") path.assure(arguments.at(0), Weakness::assertion_violation);
      path.assume(arguments.at(0));
      return _context.get_false();
    }
    if(name == "_exists" || name == "_forall") {
      auto quantifier = name == "_exists" ? Quantifier::Exists : Quantifier::ForAll;
      std::vector<Expr> variables(arguments.begin(), arguments.end() - 1);
      return QuantifiedFormula::create(quantifier, variables, arguments.back(), _context);
    }
    if(name == "_implies") return _context.apply("=>", arguments);
    if(name == "_return") return VariableConstant::create(_session.function()->return_variable(), 0, _context);

    auto function = _session.module().get_function(name.str());
    if(!function || function->parameters().size() != arguments.size()) unsupported(expr);

    // Keep source argument positions separate from the extra array-size slots in HCVC.
    std::vector<Expr> inputs;
    for(const auto &argument: arguments) {
      inputs.push_back(argument);
      if(argument->type()->is_array()) {
        auto variable = variable_of(argument);
        if(!variable) unsupported(expr);
        inputs.push_back(path.store().value(variable->size_variable()));
      }
    }
    path.emit(function->precondition_pred(), inputs);
    path.assume(function->precondition_pred(), inputs);

    auto result = _context.get_true();
    if(function->return_variable()) {
      result = _session.return_symbol(function->return_type());
      inputs.push_back(result);
    }
    for(std::size_t i = 0; i < arguments.size(); i++) {
      if(function->parameters()[i]->is_modified()) {
        inputs.push_back(path.store().advance(variable_of(arguments[i])));
      }
    }
    path.assume(function->summary_pred(), inputs);
    return result;
  }

}
