//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "lemmas.hh"

#include <algorithm>
#include "../variables.hh"

namespace tapis::aggregation {

  namespace tf = termface::core;

  //*-- Lemmas
  Lemmas::Lemmas(Definitions &definitions, const tf::Expr &formula) : _definitions(definitions) {
    Terms bound;
    collect(formula, bound);
  }

  void Lemmas::collect(const Expr &expression, Terms &bound) {
    if(auto binder = std::dynamic_pointer_cast<tf::QuantifiedExpr>(expression)) {
      auto depth = bound.size();
      bound.insert(bound.end(), binder->variables().begin(), binder->variables().end());
      collect(binder->formula(), bound);
      bound.resize(depth);
      return;
    }
    auto app = std::dynamic_pointer_cast<tf::AppExpr>(expression);
    if(!app) { return; }
    auto &context = expression->context();
    const auto &args = app->arguments();
    auto op = std::dynamic_pointer_cast<tf::OpAppExpr>(expression);
    if(!bound.empty() && op && op->$operator() == context.Bool.operators.eq.get() && args.size() == 2) {
      // The equality may occur under either polarity. Use it to suggest
      // terms only and give every segment lemma its own complete guard.
      for(unsigned i = 0; i < 2; ++i) {
        auto read = std::dynamic_pointer_cast<tf::OpAppExpr>(args[i]);
        if(!read || read->$operator() != context.Array.operators.select.get()) { continue; }
        if(std::ranges::find(bound, read->arguments().front()) != bound.end()) { continue; }
        auto other = args[1 - i];
        auto rhs = std::dynamic_pointer_cast<tf::OpAppExpr>(other);
        if(rhs && rhs->$operator() == context.Array.operators.select.get()) {
          other = rhs->arguments().front();
        } else if(!other->sort()->is_int() || (!other->is_literal() && !other->is_constant())) {
          continue;
        }
        auto free = symbols::free_variables(other);
        if(std::ranges::any_of(bound, [&](const auto &v) { return free.contains(v); })) { continue; }
        _comparisons[read->arguments().front()].push_back(other);
      }
    }
    for(const auto &argument: args) { collect(argument, bound); }
  }

  tf::Expr Lemmas::instantiate(const Term &term) const {
    auto &context = term.array()->context();
    auto zero = context.Int.value("0")->expr(), one = context.Int.value("1")->expr();
    const auto &l = term.lower(), &u = term.upper();
    auto length = context.ite(context.lt(l, u), context.sub(u, l), zero);
    Terms facts{_definitions.step(term, context.sub(u, one)), _definitions.step(term, l)};
    auto value = term.expression();
    auto target = term.counted_value();
    if(target) {
      facts.push_back(context.le(zero, value));
      facts.push_back(context.le(value, length));
    }
    // A chain of stores in SSA may have intermediate arrays that never
    // occur in the classifier. Relate their ranges at the same endpoints.
    for(const auto &[array, comparisons]: _comparisons) {
      if(!array->is_constant() || !array->sort()->equals(term.array()->sort())) { continue; }
      for(const auto &other: comparisons) {
        auto k = context.fresh_constant("!index", context.Int.sort());
        auto inside = context.And(context.le(l, k), context.lt(k, u));
        bool copy = other->sort()->is_array();
        auto equal = context.eq(context.select(array, k), copy ? context.select(other, k) : other);
        auto guard = context.forall({k}, context.implies(inside, equal));
        auto result = copy     ? _definitions.range(term, other)
                      : target ? context.ite(context.eq(target, other), length, zero)
                               : context.mul(length, other);
        facts.push_back(context.implies(guard, context.eq(_definitions.range(term, array), result)));
        if(copy && array == term.array()) {
          // A write at u-1 changes the last contribution. Instantiate the
          // step on its source too, even if only its shorter prefix occurs.
          auto source = Term::match(Term::make(other, l, u, target));
          facts.push_back(_definitions.step(*source, context.sub(u, one)));
          facts.push_back(_definitions.step(*source, l));
        }
      }
    }
    return context.And(std::move(facts));
  }

} // namespace tapis::aggregation
