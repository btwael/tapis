//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "definitions.hh"

#include <algorithm>
#include <unordered_map>
#include <utility>
#include <vector>
#include "rewrite.hh"

namespace tapis::aggregation {

  namespace tf = termface::core;

  //*-- Definitions
  Definitions::Definitions(tf::Context &context)
      : _context(context), _zero(context.Int.value("0")->expr()), _one(context.Int.value("1")->expr()) {}

  tf::Expr Definitions::contribution(const Expr &value, const Expr &target) const {
    return target ? _context.ite(_context.eq(value, target), _one, _zero) : value;
  }

  tf::Expr Definitions::prefix(const Expr &array, const Expr &end, const Expr &target) {
    if(end->sy_equals(_zero)) { return _zero; }
    auto &context = _context;
    if(auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(array)) {
      const auto &args = app->arguments();
      if(context.Array.constant_sort(app->$operator())) { return context.mul(end, contribution(args[0], target)); }
      if(app->$operator() == context.Bool.operators.ite.get()) {
        return context.ite(args[0], prefix(args[1], end, target), prefix(args[2], end, target));
      }
      if(app->$operator() == context.Array.operators.store.get()) {
        // A write below zero contributes with the opposite sign when
        // traversing the prefix from zero to a negative endpoint.
        const auto &index = args[1];
        auto previous = contribution(context.select(args[0], index), target);
        auto delta = context.sub(contribution(args[2], target), previous);
        auto change = context.sub(context.ite(context.lt(index, end), delta, _zero),
                                  context.ite(context.lt(index, _zero), delta, _zero));
        return context.add(prefix(args[0], end, target), change);
      }
    }
    auto &function = target ? _count : _sum;
    if(!function) {
      auto integer = context.Int.sort();
      std::vector<tf::Sort> domain{array->sort(), integer};
      if(target) { domain.push_back(integer); }
      function = context.fresh_constant("!prefix", context.UF.sort(std::move(domain), integer));
    }
    auto value = target ? context.apply(function, {array, end, target}) : context.apply(function, {array, end});
    return context.ite(context.eq(end, _zero), _zero, value);
  }

  tf::Expr Definitions::range(const Term &term, const Expr &array) {
    auto target = term.counted_value();
    auto first = prefix(array, term.lower(), target);
    auto last = prefix(array, term.upper(), target);
    return _context.ite(_context.lt(term.lower(), term.upper()), _context.sub(last, first), _zero);
  }

  tf::Expr Definitions::step(const Term &term, const Expr &index) {
    auto target = term.counted_value();
    auto before = prefix(term.array(), index, target);
    auto after = prefix(term.array(), _context.add(index, _one), target);
    return _context.eq(after, _context.add(before, term.contribution(index)));
  }

  tf::Expr Definitions::recurrence(const Term &term) {
    // Constraining each step of the requested segment suffices for its
    // difference. No induction or recursion over the whole array is needed.
    auto k = _context.fresh_constant("!index", _context.Int.sort());
    auto inside = _context.And(_context.le(term.lower(), k), _context.lt(k, term.upper()));
    return _context.forall({k}, _context.implies(inside, step(term, k)));
  }

  tf::Expr Definitions::expand(const Term &term, unsigned width) const {
    auto &context = _context;
    auto offset = [&](unsigned i) { return context.add(term.lower(), context.Int.value(std::to_string(i))->expr()); };
    std::vector<Expr> contributions;
    for(unsigned i = 0; i < width; ++i) {
      auto index = offset(i);
      contributions.push_back(context.ite(context.lt(index, term.upper()), term.contribution(index), _zero));
    }
    auto exact = context.eq(term.expression(), context.add(std::move(contributions)));
    return context.And(context.le(term.upper(), offset(width)), exact);
  }

  tf::Expr Definitions::sparse(const Expr &formula, unsigned width) {
    auto &context = _context;
    auto integer = context.Int.sort();
    std::unordered_map<Expr, Expr> arrays;
    bool supported = true;
    auto instantiate = [&](const Term &term, const Expr &original, const auto &bound) {
      const auto &array = term.array();
      if(!array->is_constant() || std::ranges::find(bound, array) != bound.end()) {
        supported = false;
        return original;
      }
      auto &model = arrays[array];
      if(!model) {
        model = context.Array.constant(integer, _zero);
        for(unsigned i = 0; i < width; ++i) {
          auto k = context.fresh_constant("!position", integer);
          auto value = context.fresh_constant("!cell", integer);
          model = context.store(model, k, value);
        }
      }
      return range(term, model);
    };
    auto result = rewrite(formula, instantiate, true);
    if(!supported) { return nullptr; }
    std::vector<Expr> conditions{result};
    for(const auto &[array, model]: arrays) { conditions.push_back(context.eq(array, model)); }
    return context.And(std::move(conditions));
  }

} // namespace tapis::aggregation
