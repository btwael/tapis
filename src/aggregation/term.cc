//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/aggregation/term.hh"

#include "termface/core/context.hh"

namespace tapis::aggregation {

  namespace tf = termface::core;

  namespace {

    // The marker survives Termface substitutions. A user function with the
    // same name and type must never acquire aggregate semantics by accident.
    class Symbol final: public tf::Constant {
    public:
      Symbol(tf::Context &context, bool count)
          : tf::Constant(count ? "count" : "sum", signature(context, count), context) {}

    private:
      static tf::Sort signature(tf::Context &context, bool count) {
        auto integer = context.Int.sort();
        std::vector<tf::Sort> domain{context.Array.sort(integer, integer), integer, integer};
        if(count) { domain.push_back(integer); }
        return context.UF.sort(std::move(domain), integer);
      }
    };

  } // namespace

  //*-- Term
  tf::Expr Term::make(tf::Expr array, tf::Expr lower, tf::Expr upper, tf::Expr target) {
    auto &context = array->context();
    if(array->sort()->is_sized_array()) {
      if(target) { return context.SizedArray.count(array, lower, upper, target); }
      return context.SizedArray.sum(array, lower, upper);
    }
    auto symbol = std::make_shared<Symbol>(context, target != nullptr);
    if(target) { return context.apply(symbol, {array, lower, upper, target}); }
    return context.apply(symbol, {array, lower, upper});
  }

  std::optional<Term> Term::match(const tf::Expr &expression) {
    if(auto uf = std::dynamic_pointer_cast<tf::UFAppExpr>(expression)) {
      if(!std::dynamic_pointer_cast<Symbol>(uf->uf())) { return std::nullopt; }
      auto kind = uf->arguments().size() == 4 ? Kind::count : Kind::sum;
      return Term(kind, std::move(uf));
    }
    auto application = std::dynamic_pointer_cast<tf::OpAppExpr>(expression);
    if(!application) { return std::nullopt; }
    const auto &operators = expression->context().SizedArray.operators;
    auto op = application->$operator();
    if(op == operators.sum.get()) { return Term(Kind::sum, std::move(application)); }
    if(op == operators.count.get()) { return Term(Kind::count, std::move(application)); }
    return std::nullopt;
  }

  tf::Expr Term::counted_value() const { return _kind == Kind::count ? _application->arguments()[3] : nullptr; }

  tf::Expr Term::prefix(tf::Expr end) const {
    auto &context = _application->context();
    auto zero = context.Int.value("0")->expr();
    return make(array(), zero, std::move(end), counted_value());
  }

  tf::Expr Term::as_prefix_difference() const {
    auto &context = _application->context();
    auto zero = context.Int.value("0")->expr();
    // Same-named indices from different quantifier scopes can have different values.
    if(lower() == upper()) { return zero; }
    if(lower()->sy_equals(zero)) { return _application; }
    auto signed_prefix = [&](const tf::Expr &end) {
      auto value = prefix(end);
      if(!native()) { return value; }
      auto backward = make(array(), end, zero, counted_value());
      return context.ite(context.lt(end, zero), context.neg(backward), value);
    };
    return context.ite(context.lt(lower(), upper()), context.sub(signed_prefix(upper()), signed_prefix(lower())), zero);
  }

  tf::Expr Term::contribution(const tf::Expr &index) const {
    auto &context = _application->context();
    auto zero = context.Int.value("0")->expr();
    auto element = native() ? context.select(array(), index) : context.SizedArray.select(array(), index, zero);
    if(_kind == Kind::sum) { return element; }

    // The fallback value of select is not an occurrence of zero.
    auto hit = context.eq(element, counted_value());
    if(!native()) {
      auto valid = context.And(context.le(zero, index), context.lt(index, context.SizedArray.size(array())));
      hit = context.And(valid, hit);
    }
    return context.ite(hit, context.Int.value("1")->expr(), zero);
  }

} // namespace tapis::aggregation
