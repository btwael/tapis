//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/aggregation/endpoint.hh"

#include <algorithm>
#include <unordered_map>
#include "termface/core/context.hh"
#include "../variables.hh"

namespace tapis::aggregation {

  namespace tf = termface::core;

  namespace {

    using Endpoints = std::vector<std::pair<tf::Expr, tf::Expr>>;
    using Terms = std::vector<tf::Expr>;

    void conjuncts(const tf::Expr &body, Terms &terms) {
      auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(body);
      if(app && app->$operator() == body->context().Bool.operators.And.get()) {
        for(const auto &arg: app->arguments()) { conjuncts(arg, terms); }
      } else {
        terms.push_back(body);
      }
    }

    // Besides q = t, a difference attribute can express q - i = c or i - q = c.
    tf::Expr definition(const tf::Expr &test, const tf::Expr &q) {
      auto &context = test->context();
      auto eq = std::dynamic_pointer_cast<tf::OpAppExpr>(test);
      if(!eq || eq->$operator() != context.Bool.operators.eq.get() || eq->arguments().size() != 2) { return nullptr; }
      for(unsigned i = 0; i < 2; ++i) {
        const auto &left = eq->arguments()[i];
        const auto &right = eq->arguments()[1 - i];
        tf::Expr value;
        if(left == q) {
          value = right;
        } else if(auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(left); app && app->arguments().size() == 2) {
          const auto &args = app->arguments();
          if(app->$operator() == context.Int.operators.sub.get()) {
            if(args[0] == q) { value = context.add(right, args[1]); }
            if(args[1] == q) { value = context.sub(args[0], right); }
          } else if(app->$operator() == context.Int.operators.add.get()) {
            if(args[0] == q) { value = context.sub(right, args[1]); }
            if(args[1] == q) { value = context.sub(right, args[0]); }
          }
        }
        if(value && !symbols::free_variables(value).contains(q)) { return value; }
      }
      return nullptr;
    }

    // The ordering domain can express q = t as two separate decisions.
    // Match the exact same term, since distinct symbols can share a name.
    tf::Expr matching_bounds(Terms &path, const tf::Expr &q, const tf::Expr &length) {
      auto &context = q->context();
      const auto &ops = context.Int.operators;
      std::unordered_map<tf::Expr, std::size_t> lower, upper;
      for(std::size_t i = 0; i < path.size(); ++i) {
        auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(path[i]);
        if(!app || app->arguments().size() != 2) { continue; }
        bool le = app->$operator() == ops.le.get();
        if(!le && app->$operator() != ops.ge.get()) { continue; }
        const auto &args = app->arguments();
        bool at_left = args[0] == q;
        if(!at_left && args[1] != q) { continue; }
        auto value = args[at_left ? 1 : 0];
        bool is_upper = at_left == le;
        auto &opposite = is_upper ? lower : upper;
        auto other = opposite.find(value);
        if(other == opposite.end()) {
          (is_upper ? upper : lower).emplace(value, i);
          continue;
        }
        if(symbols::free_variables(value).contains(q)) { continue; }
        path[i] = length ? context.le(context.Int.value("0")->expr(), value) : context.Bool.True();
        path[other->second] = length ? context.le(value, length) : context.Bool.True();
        return value;
      }
      return nullptr;
    }

    // A common definition q = t inside a quantified classifier also fixes
    // an outer endpoint, provided t is independent of every inner index.
    // Keep its range check inside the domain implication: a universal
    // classifier over an empty array imposes no restriction on t.
    tf::Expr eliminate_outer(const tf::Expr &body, const tf::Expr &q, const tf::Expr &length, Terms &bound) {
      auto &context = body->context();
      if(auto quantifier = std::dynamic_pointer_cast<tf::QuantifiedExpr>(body)) {
        auto depth = bound.size();
        const auto &variables = quantifier->variables();
        if(std::ranges::find(variables, q) != variables.end()) { return nullptr; }
        bound.insert(bound.end(), variables.begin(), variables.end());
        auto inner = eliminate_outer(quantifier->formula(), q, length, bound);
        bound.resize(depth);
        if(!inner) { return nullptr; }
        return quantifier->quantifier() == tf::Quantifier::forall ? context.forall(variables, inner)
                                                                  : context.exists(variables, inner);
      }
      auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(body);
      if(!app) { return nullptr; }
      const auto &args = app->arguments();
      if(app->$operator() == context.Bool.operators.implies.get() && !symbols::free_variables(args[0]).contains(q)) {
        auto inner = eliminate_outer(args[1], q, length, bound);
        return inner ? context.implies(args[0], inner) : nullptr;
      }
      Terms path;
      conjuncts(body, path);
      for(auto &test: path) {
        auto value = definition(test, q);
        if(!value) { continue; }
        auto free = symbols::free_variables(value);
        if(std::ranges::any_of(bound, [&](const auto &variable) { return free.contains(variable); })) { continue; }
        test = length ? context.And(context.le(context.Int.value("0")->expr(), value), context.le(value, length))
                      : context.Bool.True();
        return context.substitute_free_constants(context.And(std::move(path)), {{q, value}});
      }
      return nullptr;
    }

    // A positive leaf of a decision tree is reached through conjunctive
    // tests. An equality on this path is a definition only on this path.
    tf::Expr bind(tf::Context &context, Endpoints endpoints, Terms path) {
      auto zero = context.Int.value("0")->expr();
      for(auto it = endpoints.begin(); it != endpoints.end();) {
        const auto &[q, length] = *it;
        tf::Expr value;
        for(auto &test: path) {
          value = definition(test, q);
          if(value) {
            test = length ? context.le(zero, value) : context.Bool.True();
            break;
          }
        }
        // Clipping the aggregate at an invalid endpoint is not a witness.
        // Retain both bounds, including when another endpoint occurs in value.
        if(value) {
          if(length) { path.push_back(context.le(value, length)); }
        } else {
          value = matching_bounds(path, q, length);
        }
        if(!value) {
          ++it;
          continue;
        }
        for(auto &test: path) { test = context.substitute_free_constants(test, {{q, value}}); }
        endpoints.erase(it);
        // Revisit previous endpoints. Substituting r = i can make q <= r
        // and i <= q a matching pair for an endpoint considered earlier.
        it = endpoints.begin();
      }

      auto body = path.size() == 1 ? path.front() : context.And(path);
      if(endpoints.empty()) { return body; }
      if(path.size() == 1) {
        Terms bound;
        for(const auto &[q, length]: endpoints) {
          if(auto reduced = eliminate_outer(body, q, length, bound)) { body = std::move(reduced); }
        }
      }
      auto free = symbols::free_variables(body);
      // An unused endpoint always admits zero, even on an empty array.
      std::erase_if(endpoints, [&](const auto &entry) { return !free.contains(entry.first); });
      if(endpoints.empty()) { return body; }

      // Each decision-tree path has at most one remaining fork. Avoid an
      // exponential distribution over conjunctions of independent choices.
      std::shared_ptr<tf::OpAppExpr> fork;
      for(const auto &test: path) {
        auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(test);
        if(!app || app->$operator() != context.Bool.operators.Or.get()) { continue; }
        if(fork) {
          fork.reset();
          break;
        }
        fork = app;
      }
      if(fork) {
        path.erase(std::find(path.begin(), path.end(), fork));
        Terms cases;
        for(const auto &arm: fork->arguments()) {
          auto branch = path;
          conjuncts(arm, branch);
          cases.push_back(bind(context, endpoints, std::move(branch)));
        }
        return context.Or(std::move(cases));
      }

      Terms variables, guards;
      for(const auto &[q, length]: endpoints) {
        variables.push_back(q);
        if(!length) { continue; }
        guards.push_back(context.le(zero, q));
        guards.push_back(context.le(q, length));
      }
      guards.push_back(body);
      return context.exists(std::move(variables), context.And(std::move(guards)));
    }

  } // namespace

  //*-- bind_endpoints()
  tf::Expr bind_endpoints(const Endpoints &endpoints, tf::Expr body) {
    if(endpoints.empty()) { return body; }
    Terms path;
    conjuncts(body, path);
    auto result = bind(body->context(), endpoints, std::move(path));
    if(!endpoints.front().second) { return body->context().simplify(std::move(result)); }
    return result;
  }

} // namespace tapis::aggregation
