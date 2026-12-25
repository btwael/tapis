//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "expr_compiler.hh"

#include <cassert>
#include <stdexcept>
#include "clang/AST/Expr.h"
#include "llvm/ADT/StringExtras.h"
#include "spec_parser.hh"

namespace tapis::fe::c {

  namespace {

    [[noreturn]] void unsupported(const clang::Expr *expr) {
      throw UnsupportedConstruct(std::string("Unhandled expression: ") + expr->getStmtClassName());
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

    // Keep path guards flat and simplify literal conditions as paths are joined.
    Expr connective(tf::Context &context, std::vector<Expr> terms, bool conjunction) {
      auto op = conjunction ? context.Bool.operators.And : context.Bool.operators.Or;
      auto identity = conjunction ? context.Bool.True() : context.Bool.False();
      auto absorbing = conjunction ? context.Bool.False() : context.Bool.True();
      std::vector<Expr> operands;
      for(std::size_t i = 0; i < terms.size(); ++i) {
        auto term = terms[i];
        if(term->sy_equals(identity)) continue;
        if(term->sy_equals(absorbing)) return absorbing;
        auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(term);
        if(app && app->$operator() == op.get()) {
          terms.insert(terms.end(), app->arguments().begin(), app->arguments().end());
        } else {
          operands.push_back(term);
        }
      }
      if(operands.empty()) return identity;
      if(operands.size() == 1) return operands.front();
      return context.apply(*op, std::move(operands));
    }

    Expr read(tf::Context &context, const Expr &array, const Expr &index) {
      auto sort = std::dynamic_pointer_cast<tf::SizedArraySort>(array->sort());
      if(!sort) throw std::invalid_argument("Expected an array for subscripting");
      auto fallback = sort->element()->is_bool() ? context.Bool.False() : context.Int.value("0")->expr();
      return context.SizedArray.select(array, index, fallback);
    }

  } // namespace

  Expr truth_value(const Expr &value) {
    if(value->sort()->is_bool()) return value;
    if(!value->sort()->is_int()) throw UnsupportedConstruct("Expected an integer or Boolean condition");
    auto &context = value->context();
    auto zero = context.Int.value("0")->expr();
    if(value->is_literal()) return context.Bool.value(!value->sy_equals(zero))->expr();
    return context.Not(context.eq(value, zero));
  }

  Expr integer_value(const Expr &value) {
    if(!value->sort()->is_bool()) return value;
    auto &context = value->context();
    auto one = context.Int.value("1")->expr();
    auto zero = context.Int.value("0")->expr();
    if(value->is_literal()) return value->sy_equals(context.Bool.True()) ? one : zero;
    return context.ite(value, one, zero);
  }

  Expr convert_value(const Expr &value, const tf::Sort &target) {
    if(target->is_bool()) return truth_value(value);
    if(target->is_int()) return integer_value(value);
    return value;
  }

  Expr conjunction(tf::Context &context, std::vector<Expr> terms) {
    return connective(context, std::move(terms), true);
  }

  Expr apply_operator(tf::Context &context, const std::string &name, std::vector<Expr> arguments) {
    if(name == "and" || name == "or") return connective(context, std::move(arguments), name == "and");
    if(name == "[]" && arguments.size() == 2) return read(context, arguments[0], arguments[1]);
    if(name == "[]" && arguments.size() == 3) {
      return context.SizedArray.store(arguments[0], arguments[1], arguments[2]);
    }
    if(name == "sum") return context.apply(*context.SizedArray.operators.sum, std::move(arguments));
    if(name == "count") return context.apply(*context.SizedArray.operators.count, std::move(arguments));
    if(name == "-" && arguments.size() == 1) return context.neg(arguments[0]);
    if(name == "/" && arguments.size() == 2) return context.div(arguments[0], arguments[1]);

    const auto &b = context.Bool.operators;
    const auto &i = context.Int.operators;
    for(auto op: {b.Not.get(), b.Xor.get(), b.implies.get(), b.ite.get(), b.eq.get(), b.distinct.get(), i.add.get(),
                  i.sub.get(), i.mul.get(), i.mod.get(), i.lt.get(), i.le.get(), i.gt.get(), i.ge.get()}) {
      if(name == op->name()) return context.apply(*op, std::move(arguments));
    }
    return nullptr;
  }

  //*-- ExprCompiler
  ExprCompiler::ExprCompiler(CompilerSession &session) : _session(session), _context(session.context()) {}

  ExprCompiler::Evaluations ExprCompiler::compile(clang::Expr *expr, Path path) {
    expr = expr->IgnoreParenImpCasts();
    if(auto ref = llvm::dyn_cast<clang::DeclRefExpr>(expr)) {
      auto name = ref->getDecl()->getName();
      if(name == "false") return single(_context.Bool.False(), std::move(path));
      if(name == "true") return single(_context.Bool.True(), std::move(path));
      auto value = path.store().value(variable_of(ref, path));
      return single(value, std::move(path));
    }
    if(auto literal = llvm::dyn_cast<clang::IntegerLiteral>(expr)) {
      auto type = _session.compile_type(literal->getType());
      auto value = _context.Int.value(llvm::toString(literal->getValue(), 10, !type.is_unsigned))->expr();
      if(type.is_unsigned) _session.set_unsigned(value);
      return single(value, std::move(path));
    }
    if(auto array = llvm::dyn_cast<clang::ArraySubscriptExpr>(expr)) return compile(array, std::move(path));
    if(auto unary = llvm::dyn_cast<clang::UnaryOperator>(expr)) return compile(unary, std::move(path));
    if(auto binary = llvm::dyn_cast<clang::BinaryOperator>(expr)) return compile(binary, std::move(path));
    if(auto conditional = llvm::dyn_cast<clang::ConditionalOperator>(expr))
      return compile(conditional, std::move(path));
    if(auto call = llvm::dyn_cast<clang::CallExpr>(expr)) return compile(call, std::move(path));
    unsupported(expr);
  }

  Expr ExprCompiler::translate(clang::Expr *expr, Path path, const Expr &guard) {
    if(guard) path.assume(guard);
    auto results = compile(expr, std::move(path));
    assert(results.size() == 1);
    return results.front().value;
  }

  PathSet ExprCompiler::execute(clang::Expr *expr, PathSet paths) {
    PathSet result;
    for(auto &path: paths) {
      for(auto &evaluation: compile(expr, std::move(path))) { result.add(std::move(evaluation.path)); }
    }
    return result;
  }

  std::pair<PathSet, PathSet> ExprCompiler::split(clang::Expr *condition, PathSet paths) {
    PathSet positive, negative;
    for(auto &path: paths) {
      for(auto &[guard, next]: compile(condition, std::move(path))) {
        guard = truth_value(guard);
        if(guard->sy_equals(_context.Bool.True())) {
          positive.add(std::move(next));
        } else if(guard->sy_equals(_context.Bool.False())) {
          negative.add(std::move(next));
        } else {
          auto other = next;
          next.assume(guard);
          other.assume(_context.Not(guard));
          positive.add(std::move(next));
          negative.add(std::move(other));
        }
      }
    }
    return {std::move(positive), std::move(negative)};
  }

  void ExprCompiler::mark_data(Variable *variable, const Expr &value) {
    auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(value);
    if(variable && app && app->$operator() == value->context().SizedArray.operators.select.get()) {
      variable->is_data = true;
    }
  }

  void ExprCompiler::check_index(const Path &path, Variable *variable, const Expr &index, bool write) const {
    auto size = _context.SizedArray.size(path.store().value(variable));
    auto zero = _context.Int.value("0")->expr();
    path.assure(_context.ge(index, zero), write ? Weakness::buffer_under_write : Weakness::buffer_under_read);
    path.assure(_context.lt(index, size), write ? Weakness::buffer_over_write : Weakness::buffer_over_read);
  }

  ExprCompiler::Evaluations ExprCompiler::compile(clang::ArraySubscriptExpr *expr, Path path) {
    auto array = variable_of(expr->getBase(), path);
    auto results = compile(expr->getIdx(), std::move(path));
    for(auto &[index, next]: results) {
      index = integer_value(index);
      check_index(next, array, index, false);
      index = read(_context, next.store().value(array), index);
      if(array->type.is_unsigned) _session.set_unsigned(index);
    }
    return results;
  }

  ExprCompiler::Evaluations ExprCompiler::assign(clang::Expr *lhs, clang::Expr *rhs, Path path) {
    lhs = lhs->IgnoreParenImpCasts();
    Evaluations results;
    for(auto &[value, next]: compile(rhs, std::move(path))) {
      if(auto element = llvm::dyn_cast<clang::ArraySubscriptExpr>(lhs)) {
        auto array = variable_of(element->getBase(), next);
        auto sort = std::static_pointer_cast<tf::SizedArraySort>(array->type.sort);
        value = convert_value(value, sort->element());
        for(auto &[index, updated]: compile(element->getIdx(), std::move(next))) {
          index = integer_value(index);
          check_index(updated, array, index, true);
          auto previous = updated.store().value(array);
          auto symbol = updated.store().advance(array);
          updated.assume(_context.eq(symbol, _context.SizedArray.store(previous, index, value)));
          // The assignment expression evaluates to the element stored.
          results.push_back({value, std::move(updated)});
        }
      } else {
        auto variable = variable_of(lhs, next);
        auto symbol = next.store().advance(variable);
        next.assume(_context.eq(symbol, convert_value(value, variable->type.sort)));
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
      if(op == "and" || op == "or") {
        left = truth_value(left);
        auto guard = op == "and" ? left : _context.Not(left);
        if(expr->getRHS()->HasSideEffects(_session.ast())) {
          auto skipped = next;
          skipped.assume(_context.Not(guard));
          results.push_back({op == "and" ? _context.Bool.False() : _context.Bool.True(), std::move(skipped)});
          next.assume(guard);
          for(auto &[right, updated]: compile(expr->getRHS(), std::move(next))) {
            results.push_back({truth_value(right), std::move(updated)});
          }
        } else {
          // A pure RHS needs no path split, but its reads are conditional.
          auto right = truth_value(translate(expr->getRHS(), next, guard));
          results.push_back({apply_operator(_context, op, {left, right}), std::move(next)});
        }
        continue;
      }

      for(auto &[right, updated]: compile(expr->getRHS(), std::move(next))) {
        mark_data(_session.variable_of(left), right);
        mark_data(_session.variable_of(right), left);
        bool boolean_equality = (op == "=" || op == "!=") && left->sort()->is_bool() && right->sort()->is_bool();
        auto lhs = boolean_equality ? left : integer_value(left);
        auto rhs = boolean_equality ? right : integer_value(right);
        auto value = op == "!=" ? _context.Not(_context.eq(lhs, rhs)) : apply_operator(_context, op, {lhs, rhs});
        if(!value) unsupported(expr);
        if(value->sort()->is_int() && _session.is_unsigned(left)) _session.set_unsigned(value);
        results.push_back({value, std::move(updated)});
      }
    }
    return results;
  }

  ExprCompiler::Evaluations ExprCompiler::compile(clang::ConditionalOperator *expr, Path path) {
    auto positive = expr->getTrueExpr();
    auto negative = expr->getFalseExpr();
    auto type = _session.compile_type(expr->getType());
    if(!type.sort || type.sort->is_sized_array()) unsupported(expr);

    Evaluations results;
    for(auto &[condition, next]: compile(expr->getCond(), std::move(path))) {
      auto guard = truth_value(condition);
      auto other = _context.Not(guard);
      if(!positive->HasSideEffects(_session.ast()) && !negative->HasSideEffects(_session.ast())) {
        auto yes = convert_value(translate(positive, next, guard), type.sort);
        auto no = convert_value(translate(negative, next, other), type.sort);
        auto value = _context.ite(guard, yes, no);
        if(type.is_unsigned) _session.set_unsigned(value);
        results.push_back({value, std::move(next)});
      } else {
        auto branch = [&](clang::Expr *arm, const Expr &test, Path current) {
          current.assume(test);
          for(auto &[value, updated]: compile(arm, std::move(current))) {
            results.push_back({convert_value(value, type.sort), std::move(updated)});
          }
        };
        branch(positive, guard, next);
        branch(negative, other, std::move(next));
      }
    }
    return results;
  }

  ExprCompiler::Evaluations ExprCompiler::compile(clang::UnaryOperator *expr, Path path) {
    if(expr->isIncrementDecrementOp()) {
      auto variable = variable_of(expr->getSubExpr(), path);
      auto previous = path.store().value(variable);
      auto next = path.store().advance(variable);
      auto one = _context.Int.value("1")->expr();
      auto operand = integer_value(previous);
      auto value = expr->isIncrementOp() ? _context.add(operand, one) : _context.sub(operand, one);
      path.assume(_context.eq(next, convert_value(value, variable->type.sort)));
      return single(expr->isPostfix() ? previous : next, std::move(path));
    }

    auto results = compile(expr->getSubExpr(), std::move(path));
    for(auto &result: results) {
      if(expr->getOpcode() == clang::UO_LNot) {
        result.value = _context.Not(truth_value(result.value));
      } else if(expr->getOpcode() == clang::UO_Minus) {
        auto value = _context.neg(integer_value(result.value));
        if(_session.is_unsigned(result.value)) _session.set_unsigned(value);
        result.value = value;
      } else {
        unsupported(expr);
      }
    }
    return results;
  }

  ExprCompiler::Evaluations ExprCompiler::compile(clang::CallExpr *expr, Path path) {
    auto callee = expr->getDirectCallee();
    if(!callee) { throw std::invalid_argument("Indirect function calls are not supported."); }
    auto name = callee->getName();
    if(name == "assert_exp" || name == "assume_exp") {
      auto arg = expr->getNumArgs() ? expr->getArg(0)->IgnoreImplicit() : nullptr;
      auto literal = llvm::dyn_cast_or_null<clang::StringLiteral>(arg);
      if(!literal) { throw std::invalid_argument(name.str() + " expects a string literal argument."); }
      auto formula = parse_specification(literal->getString().str(), path.store(), _context);
      if(name == "assert_exp") path.assure(formula, Weakness::assertion_violation);
      path.assume(formula);
      return single(_context.Bool.False(), std::move(path));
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
      auto condition = truth_value(arguments.at(0));
      if(name == "assert") path.assure(condition, Weakness::assertion_violation);
      path.assume(condition);
      return _context.Bool.False();
    }
    if(name == "_exists" || name == "_forall") {
      if(arguments.empty()) unsupported(expr);
      auto body = truth_value(arguments.back());
      if(arguments.size() == 1) return body;
      std::vector<Expr> variables(arguments.begin(), arguments.end() - 1);
      return name == "_exists" ? _context.exists(std::move(variables), body)
                               : _context.forall(std::move(variables), body);
    }
    if(name == "_implies") {
      if(arguments.size() != 2) unsupported(expr);
      return _context.implies(truth_value(arguments[0]), truth_value(arguments[1]));
    }
    if(name == "_return") {
      if(!_session.function()->result) unsupported(expr);
      return _session.symbol(_session.function()->result, 0);
    }

    auto function = _session.get_function(name.str());
    if(!function || function->parameters.size() != arguments.size()) unsupported(expr);

    auto inputs = arguments;
    for(std::size_t i = 0; i < inputs.size(); ++i) {
      inputs[i] = convert_value(inputs[i], function->parameters[i]->type.sort);
    }
    path.emit(function->precondition, inputs);
    path.assume(function->precondition, inputs);
    auto result = _context.Bool.True();
    if(function->result) {
      result = _session.return_symbol(function->result->type);
      inputs.push_back(result);
    }
    for(std::size_t i = 0; i < arguments.size(); i++) {
      if(function->parameters[i]->modified) {
        auto variable = _session.variable_of(arguments[i]);
        if(!variable) unsupported(expr);
        inputs.push_back(path.store().advance(variable));
      }
    }
    path.assume(function->summary, inputs);
    return result;
  }

} // namespace tapis::fe::c
