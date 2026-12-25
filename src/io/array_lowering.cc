//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/io/array_lowering.hh"

#include <stdexcept>
#include <utility>
#include "aggregate_definition.hh"

namespace tapis {

  namespace tf = termface::core;

  namespace {

    tf::Sort element_type(const tf::Sort &sort) {
      auto element = std::static_pointer_cast<tf::SizedArraySort>(sort)->element();
      if(!element->is_int() && !element->is_bool()) {
        throw std::invalid_argument("SizedArray export requires integer or Boolean elements");
      }
      return element;
    }

  } // namespace

  //*-- ArrayLowering
  ArrayLowering::ArrayLowering(tf::Context &context, Prefixes *prefixes)
      : _context(context), _zero(context.Int.value("0")->expr()), _prefixes(prefixes) {}

  tf::Expr ArrayLowering::lower(const tf::Expr &expression) {
    reserve(expression);
    auto term = translate(expression);
    if(term.length) { throw std::invalid_argument("Use expand to obtain the data and length of a sized array"); }
    return term.value;
  }

  std::vector<tf::Expr> ArrayLowering::expand(const std::vector<tf::Expr> &terms) {
    for(const auto &expression: terms) { reserve(expression); }
    std::vector<tf::Expr> result;
    for(const auto &expression: terms) {
      auto term = translate(expression);
      result.push_back(term.value);
      if(term.length) { result.push_back(term.length); }
    }
    return result;
  }

  void ArrayLowering::reserve(const tf::Expr &expression) {
    if(!expression || &expression->context() != &_context) {
      throw std::invalid_argument("Expected a term from the lowering context");
    }
    if(auto constant = std::dynamic_pointer_cast<tf::Constant>(expression)) {
      _names.insert(constant->name());
    } else if(auto app = std::dynamic_pointer_cast<tf::AppExpr>(expression)) {
      for(const auto &argument: app->arguments()) { reserve(argument); }
      if(auto function = std::dynamic_pointer_cast<tf::UFAppExpr>(app)) { reserve(function->uf()); }
    } else if(auto quantified = std::dynamic_pointer_cast<tf::QuantifiedExpr>(expression)) {
      for(const auto &variable: quantified->variables()) { reserve(variable); }
      reserve(quantified->formula());
    }
  }

  ArrayLowering::Term ArrayLowering::translate(const tf::Expr &expression) {
    if(auto entry = _cache.find(expression); entry != _cache.end()) { return entry->second; }
    Term result{expression, nullptr};
    if(expression->is_constant()) {
      result = translate_constant(expression);
    } else if(auto operation = std::dynamic_pointer_cast<tf::OpAppExpr>(expression)) {
      result = translate_operation(*operation);
    } else if(auto application = std::dynamic_pointer_cast<tf::UFAppExpr>(expression)) {
      auto symbol = application->uf();
      if(auto term = aggregation::Term::match(expression)) {
        if(!_prefixes) { throw std::invalid_argument("Aggregate export requires interval definitions"); }
        auto &function = term->counted_value() ? _prefixes->interval_count : _prefixes->interval_sum;
        if(!function) {
          io::AggregateDefinition definition{term->kind(), io::AggregateDefinition::Form::interval};
          function = _context.fresh_constant(definition.name(), symbol->sort());
        }
        symbol = function;
      } else {
        symbol = translate(symbol).value;
      }
      result.value = _context.apply(symbol, expand(application->arguments()));
    } else if(auto quantified = std::dynamic_pointer_cast<tf::QuantifiedExpr>(expression)) {
      result.value = translate_quantifier(*quantified);
    } else if(expression->sort()->is_sized_array()) {
      auto literal = std::static_pointer_cast<tf::Literal>(expression);
      auto array = std::static_pointer_cast<tf::SizedArrayValue>(literal->value());
      auto element = element_type(expression->sort());
      auto initial = element->is_bool() ? _context.Bool.False() : _zero;
      result.value = _context.Array.constant(_context.Int.sort(), initial);
      for(std::size_t i = 0; i < array->size(); ++i) {
        auto index = _context.Int.value(std::to_string(i))->expr();
        result.value = _context.store(result.value, index, array->elements()[i]->expr());
      }
      result.length = _context.Int.value(std::to_string(array->size()))->expr();
    }
    _cache.emplace(expression, result);
    return result;
  }

  ArrayLowering::Term ArrayLowering::translate_constant(const tf::Expr &expression) {
    const auto &name = std::static_pointer_cast<tf::Constant>(expression)->name();
    if(expression->sort()->is_sized_array()) {
      auto data = _context.Array.constant(name, _context.Int.sort(), element_type(expression->sort()));
      auto length = name + "!size";
      auto size = _names.contains(length) ? _context.fresh_constant(length, _context.Int.sort())
                                          : _context.Int.constant(length);
      return {data, size};
    }
    if(auto function = std::dynamic_pointer_cast<tf::UFSort>(expression->sort())) {
      if(function->range()->is_sized_array()) {
        throw std::invalid_argument("SizedArray-valued functions cannot be exported as predicates");
      }
      std::vector<tf::Sort> domain;
      for(const auto &sort: function->domain()) {
        if(sort->is_sized_array()) {
          domain.push_back(_context.Array.sort(_context.Int.sort(), element_type(sort)));
          domain.push_back(_context.Int.sort());
        } else {
          domain.push_back(sort);
        }
      }
      if(domain.size() != function->domain().size()) {
        return {_context.UF.constant(name, std::move(domain), function->range()), nullptr};
      }
    }
    return {expression, nullptr};
  }

  ArrayLowering::Term ArrayLowering::translate_operation(const tf::OpAppExpr &operation) {
    const auto &arrays = _context.SizedArray.operators;
    auto op = operation.$operator();
    std::vector<Term> args;
    for(const auto &argument: operation.arguments()) { args.push_back(translate(argument)); }

    if(op == arrays.size.get()) { return {args[0].length, nullptr}; }
    if(op == arrays.sum.get() || op == arrays.count.get()) {
      return {aggregate(args, op == arrays.count.get()), nullptr};
    }
    if(op == arrays.select.get() || op == arrays.store.get()) {
      const auto &[data, length] = args[0];
      const auto &index = args[1].value;
      auto guard = in_bounds(index, length);
      if(op == arrays.select.get()) {
        return {_context.ite(guard, read(operation.arguments()[0], index), args[2].value), nullptr};
      }
      auto updated = _context.store(data, index, args[2].value);
      return {_context.ite(guard, updated, data), length};
    }
    const auto &boolean = _context.Bool.operators;
    if(op == boolean.ite.get() && args[1].length) {
      return {_context.ite(args[0].value, args[1].value, args[2].value),
              _context.ite(args[0].value, args[1].length, args[2].length)};
    }
    if((op == boolean.eq.get() || op == boolean.distinct.get()) && !args.empty() && args[0].length) {
      std::vector<tf::Expr> conditions;
      for(std::size_t i = 1; i < args.size(); ++i) {
        if(op == boolean.eq.get()) {
          conditions.push_back(equal(args[0], args[i]));
        } else {
          for(std::size_t j = 0; j < i; ++j) { conditions.push_back(_context.Not(equal(args[j], args[i]))); }
        }
      }
      return {_context.And(std::move(conditions)), nullptr};
    }

    std::vector<tf::Expr> operands;
    for(const auto &argument: args) {
      if(argument.length) { throw std::invalid_argument("Unsupported SizedArray operator " + op->name()); }
      operands.push_back(argument.value);
    }
    return {_context.apply(*op, std::move(operands)), nullptr};
  }

  tf::Expr ArrayLowering::aggregate(const std::vector<Term> &arguments, bool count) {
    if(!_prefixes) { throw std::invalid_argument("Aggregate export requires prefix definitions"); }
    const auto &[data, length] = arguments[0];
    auto &symbol = count ? _prefixes->count : _prefixes->sum;
    if(!symbol) {
      auto integer = _context.Int.sort();
      std::vector<tf::Sort> domain{data->sort(), integer};
      if(count) { domain.push_back(integer); }
      using Kind = io::AggregateDefinition::Kind;
      io::AggregateDefinition definition{count ? Kind::count : Kind::sum, io::AggregateDefinition::Form::prefix};
      symbol = _context.fresh_constant(definition.name(), _context.UF.sort(std::move(domain), integer));
    }

    // The recursive definition returns zero at nonpositive endpoints. Cap the
    // upper end here so that count never observes the backing array's tail.
    auto prefix = [&](const tf::Expr &end) {
      auto clipped = _context.ite(_context.lt(end, length), end, length);
      std::vector<tf::Expr> operands{data, clipped};
      if(count) { operands.push_back(arguments[3].value); }
      return _context.apply(symbol, std::move(operands));
    };
    const auto &lower = arguments[1].value;
    const auto &upper = arguments[2].value;
    if(lower->sy_equals(_zero)) { return prefix(upper); }
    return _context.ite(_context.lt(lower, upper), _context.sub(prefix(upper), prefix(lower)), _zero);
  }

  tf::Expr ArrayLowering::translate_quantifier(const tf::QuantifiedExpr &quantified) {
    std::vector<tf::Expr> variables, guards;
    for(const auto &variable: quantified.variables()) {
      auto term = translate(variable);
      variables.push_back(term.value);
      if(term.length) {
        variables.push_back(term.length);
        guards.push_back(_context.le(_zero, term.length));
      }
    }
    auto body = translate(quantified.formula()).value;
    if(quantified.quantifier() == tf::Quantifier::forall) {
      if(!guards.empty()) {
        // Keep a single Horn implication and its original consequent.
        auto implication = std::dynamic_pointer_cast<tf::OpAppExpr>(body);
        if(implication && implication->$operator() == _context.Bool.operators.implies.get()) {
          guards.push_back(implication->arguments()[0]);
          body = implication->arguments()[1];
        }
        body = _context.implies(_context.And(std::move(guards)), body);
      }
      return _context.forall(std::move(variables), body);
    }
    if(!guards.empty()) {
      guards.push_back(body);
      body = _context.And(std::move(guards));
    }
    return _context.exists(std::move(variables), body);
  }

  tf::Expr ArrayLowering::in_bounds(const tf::Expr &index, const tf::Expr &length) const {
    return _context.And(_context.le(_zero, index), _context.lt(index, length));
  }

  tf::Expr ArrayLowering::read(const tf::Expr &array, const tf::Expr &index) {
    // The caller guards the read, so a write at the same index is in bounds.
    // Keep a chain of SSA updates linear instead of duplicating each prior array.
    auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(array);
    if(app && app->$operator() == _context.SizedArray.operators.store.get()) {
      const auto &args = app->arguments();
      auto same = _context.eq(index, translate(args[1]).value);
      return _context.ite(same, translate(args[2]).value, read(args[0], index));
    }
    return _context.select(translate(array).value, index);
  }

  tf::Expr ArrayLowering::equal(const Term &left, const Term &right) const {
    // Array tails are unobservable. Compare exactly the common finite prefix.
    auto index = _context.fresh_constant("!array.index", _context.Int.sort());
    auto same = _context.eq(_context.select(left.value, index), _context.select(right.value, index));
    auto elements = _context.forall({index}, _context.implies(in_bounds(index, left.length), same));
    return _context.And(_context.eq(left.length, right.length), elements);
  }

} // namespace tapis
