//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/aggregation/encoding.hh"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include "termface/core/context.hh"
#include "tapis/aggregation/term.hh"
#include "../variables.hh"

namespace tapis::aggregation {

  namespace tf = termface::core;

  namespace {

    // Ordinary programs need no rewriter, lemma collection or fresh symbols.
    bool contains(const tf::Expr &expression) {
      if(expression->is_quantified()) {
        return contains(static_cast<const tf::QuantifiedExpr &>(*expression).formula());
      }
      if(!expression->is_application()) { return false; }
      const auto &application = static_cast<const tf::AppExpr &>(*expression);
      if(application.is_op_app()) {
        auto op = static_cast<const tf::OpAppExpr &>(*expression).$operator();
        const auto &arrays = expression->context().SizedArray.operators;
        if(op == arrays.sum.get() || op == arrays.count.get()) { return true; }
      }
      const auto &args = application.arguments();
      return std::any_of(args.begin(), args.end(), contains);
    }

    //*-- Rewriter
    /// Keep aggregate operands inside their original quantifier scopes.
    template<typename Replace>
    tf::Expr rewrite(const tf::Expr &formula, Replace replace) {
      auto &context = formula->context();
      std::vector<tf::Expr> bound;
      auto visit = [&](auto &self, const tf::Expr &expression) -> tf::Expr {
        if(auto quantified = std::dynamic_pointer_cast<tf::QuantifiedExpr>(expression)) {
          auto depth = bound.size();
          const auto &variables = quantified->variables();
          bound.insert(bound.end(), variables.begin(), variables.end());
          auto body = self(self, quantified->formula());
          bound.resize(depth);
          if(body == quantified->formula()) { return expression; }
          return quantified->quantifier() == tf::Quantifier::forall ? context.forall(variables, body)
                                                                    : context.exists(variables, body);
        }
        auto application = std::dynamic_pointer_cast<tf::AppExpr>(expression);
        if(!application) { return expression; }
        const auto &args = application->arguments();
        std::vector<tf::Expr> updated;
        for(std::size_t i = 0; i < args.size(); ++i) {
          auto next = self(self, args[i]);
          if(next != args[i]) {
            if(updated.empty()) { updated = args; }
            updated[i] = std::move(next);
          }
        }
        auto result = expression;
        if(!updated.empty()) {
          if(auto op = std::dynamic_pointer_cast<tf::OpAppExpr>(expression)) {
            result = context.apply(*op->$operator(), std::move(updated));
          } else {
            result = context.apply(std::static_pointer_cast<tf::UFAppExpr>(expression)->uf(), std::move(updated));
          }
        }
        if(auto term = Term::match(result)) { return replace(*term, result, bound); }
        return result;
      };
      return visit(visit, formula);
    }

    bool depends_on(const tf::Expr &expression, const std::vector<tf::Expr> &bound) {
      if(bound.empty()) { return false; }
      for(const auto &variable: symbols::free_variables(expression)) {
        if(std::ranges::find(bound, variable) != bound.end()) { return true; }
      }
      return false;
    }

  } // namespace

  //*-- bounded()
  tf::Expr bounded(const tf::Expr &formula, unsigned long max_size) {
    if(!contains(formula)) { return formula; }
    auto &context = formula->context();
    std::unordered_set<tf::Expr> arrays;
    std::vector<tf::Expr> conditions;
    auto result = rewrite(formula, [&](const Term &term, const tf::Expr &original, const auto &bound) {
      // The size of an array local to a binder cannot be constrained outside it.
      if(depends_on(term.array(), bound)) { return original; }
      if(arrays.insert(term.array()).second) {
        auto size = context.SizedArray.size(term.array());
        conditions.push_back(context.le(size, context.Int.value(std::to_string(max_size))->expr()));
      }
      auto zero = context.Int.value("0")->expr();
      std::vector<tf::Expr> terms;
      for(unsigned long i = 0; i < max_size; ++i) {
        auto index = context.Int.value(std::to_string(i))->expr();
        auto inside = context.And(context.le(term.lower(), index), context.lt(index, term.upper()));
        terms.push_back(context.ite(inside, term.contribution(index), zero));
      }
      if(terms.empty()) { return zero; }
      return terms.size() == 1 ? terms.front() : context.add(std::move(terms));
    });
    if(conditions.empty()) { return result; }
    conditions.push_back(result);
    return context.And(std::move(conditions));
  }

  namespace {

    // One function per free array and operator. The true prefixes always
    // satisfy these equations. Leaving other endpoints uninterpreted lets
    // the solver prove a loop step without an unbounded recursive unfolding.
    tf::Expr relax(const tf::Expr &formula) {
      auto &context = formula->context();
      auto zero = context.Int.value("0")->expr(), one = context.Int.value("1")->expr();
      std::unordered_map<tf::Expr, tf::Expr> sums, counts;
      std::vector<tf::Expr> equations;
      bool supported = true;
      auto result = rewrite(formula, [&](const Term &term, const tf::Expr &original, const auto &bound) {
        // The native encoding handles stores via exact deltas.
        if(!term.array()->is_constant() || depends_on(term.array(), bound)) {
          supported = false;
          return original;
        }
        auto target = term.counted_value();
        auto &function = (target ? counts : sums)[term.array()];
        if(!function) {
          auto integer = context.Int.sort();
          std::vector<tf::Sort> domain{integer};
          if(target) { domain.push_back(integer); }
          function = context.fresh_constant("!prefix", context.UF.sort(std::move(domain), integer));
        }
        auto size = context.SizedArray.size(term.array());
        auto prefix = [&](const tf::Expr &end) {
          if(end->sy_equals(zero)) { return zero; }
          auto clipped = context.ite(context.lt(end, size), end, size);
          std::vector<tf::Expr> args{clipped};
          if(target) { args.push_back(target); }
          return context.ite(context.le(clipped, zero), zero, context.apply(function, std::move(args)));
        };
        auto observe = [&](const tf::Expr &end) {
          auto value = prefix(end);
          if(value != zero && !depends_on(end, bound) && (!target || !depends_on(target, bound))) {
            auto previous = context.sub(end, one);
            auto step = context.add(prefix(previous), term.contribution(previous));
            equations.push_back(context.eq(value, step));
          }
          return value;
        };
        auto upper = observe(term.upper()), lower = observe(term.lower());
        if(lower == zero) { return upper; }
        return context.ite(context.lt(term.lower(), term.upper()), context.sub(upper, lower), zero);
      });
      if(!supported || formula == result) { return nullptr; }
      if(equations.empty()) { return result; }
      equations.push_back(result);
      return context.And(std::move(equations));
    }

    // Add valid range and constant-segment lemmas to an unbounded violation.
    tf::Expr strengthen(const tf::Expr &formula) {
      auto &context = formula->context();
      const auto &arrays = context.SizedArray;
      std::unordered_map<tf::Expr, std::unordered_set<tf::Expr>> values;
      std::vector<tf::Expr> aggregates, bound;
      auto collect = [&](auto &self, const tf::Expr &expression) -> void {
        if(auto quantified = std::dynamic_pointer_cast<tf::QuantifiedExpr>(expression)) {
          auto depth = bound.size();
          const auto &variables = quantified->variables();
          bound.insert(bound.end(), variables.begin(), variables.end());
          self(self, quantified->formula());
          bound.resize(depth);
          return;
        }
        auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(expression);
        if(!app) { return; }
        const auto &args = app->arguments();
        if(Term::match(expression) && !depends_on(expression, bound)) { aggregates.push_back(expression); }
        if(!bound.empty() && app->$operator() == context.Bool.operators.eq.get() && args.size() == 2) {
          // A comparison under a binder only suggests a value. Even when it
          // occurs under a negation, the lemma below has its own full guard.
          for(unsigned i = 0; i < 2; ++i) {
            auto read = std::dynamic_pointer_cast<tf::OpAppExpr>(args[i]);
            const auto &value = args[1 - i];
            if(read && read->$operator() == arrays.operators.select.get() && value->sort()->is_int() &&
               (value->is_constant() || value->is_literal()) && !depends_on(value, bound)) {
              values[read->arguments().front()].insert(value);
            }
          }
        }
        for(const auto &argument: args) { self(self, argument); }
      };
      collect(collect, formula);
      if(aggregates.empty()) { return formula; }

      std::vector<tf::Expr> conditions{formula};
      auto zero = context.Int.value("0")->expr();
      for(const auto &expression: aggregates) {
        auto term = *Term::match(expression);
        auto size = arrays.size(term.array());
        auto first = context.ite(context.le(term.lower(), zero), zero, term.lower());
        auto end = context.ite(context.lt(term.upper(), size), term.upper(), size);
        auto length = context.ite(context.lt(first, end), context.sub(end, first), zero);
        if(term.counted_value()) {
          conditions.push_back(context.le(zero, expression));
          conditions.push_back(context.le(expression, length));
        }
        auto it = values.find(term.array());
        if(it == values.end()) { continue; }
        for(const auto &value: it->second) {
          auto k = context.fresh_constant("!index", context.Int.sort());
          auto inside = context.And(context.le(first, k), context.lt(k, end));
          auto uniform =
                  context.forall({k}, context.implies(inside, context.eq(arrays.select(term.array(), k, zero), value)));
          auto result = term.counted_value() ? context.ite(context.eq(value, term.counted_value()), length, zero)
                                             : context.mul(value, length);
          conditions.push_back(context.implies(uniform, context.eq(expression, result)));
        }
      }
      return conditions.size() == 1 ? formula : context.And(std::move(conditions));
    }

  } // namespace

  //*-- check()
  tf::CheckResult check(tf::Solver &solver, const tf::Expr &formula, unsigned long *queries) {
    auto exact = formula;
    if(contains(formula)) {
      exact = strengthen(formula);
      if(auto relaxed = relax(exact)) {
        if(queries) { ++*queries; }
        if(solver.check({relaxed}) == tf::CheckResult::unsat) { return tf::CheckResult::unsat; }
      }
    }
    if(queries) { ++*queries; }
    solver.add(exact);
    return solver.check();
  }

} // namespace tapis::aggregation
