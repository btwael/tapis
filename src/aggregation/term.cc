//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/aggregation/term.hh"

#include "termface/core/context.hh"

namespace tapis::aggregation {

  namespace tf = termface::core;

  //*-- Term
  std::optional<Term> Term::match(const tf::Expr &expression) {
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
    if(_kind == Kind::sum) { return context.SizedArray.sum(array(), zero, std::move(end)); }
    return context.SizedArray.count(array(), zero, std::move(end), counted_value());
  }

  tf::Expr Term::as_prefix_difference() const {
    auto &context = _application->context();
    auto zero = context.Int.value("0")->expr();
    // Same-named indices from different quantifier scopes can have different values.
    if(lower() == upper()) { return zero; }
    if(lower()->sy_equals(zero)) { return _application; }
    return context.ite(context.lt(lower(), upper()), context.sub(prefix(upper()), prefix(lower())), zero);
  }

  tf::Expr Term::contribution(const tf::Expr &index) const {
    auto &context = _application->context();
    auto zero = context.Int.value("0")->expr();
    auto element = context.SizedArray.select(array(), index, zero);
    if(_kind == Kind::sum) { return element; }

    // The fallback value of select is not an occurrence of zero.
    auto valid = context.And(context.le(zero, index), context.lt(index, context.SizedArray.size(array())));
    auto hit = context.And(valid, context.eq(element, counted_value()));
    return context.ite(hit, context.Int.value("1")->expr(), zero);
  }

} // namespace tapis::aggregation
