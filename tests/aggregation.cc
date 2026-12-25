//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include <stdexcept>
#include <string>
#include <vector>
#include "tapis/aggregation/endpoint.hh"
#include "tapis/aggregation/term.hh"
#include "tapis/problem.hh"

namespace {

  namespace tf = termface::core;
  using tapis::aggregation::Term;

  void check(bool result, const char *description) {
    if(!result) { throw std::runtime_error(description); }
  }

  void check_terms(tf::Context &context) {
    auto integer = context.Int.sort();
    const auto &arrays = context.SizedArray;
    auto a = arrays.constant("a", integer);
    auto l = context.Int.constant("l"), u = context.Int.constant("u"), v = context.Int.constant("v");
    auto zero = context.Int.value("0")->expr();
    auto sum = Term::match(arrays.sum(a, l, u));
    auto count = Term::match(arrays.count(a, l, u, v));
    check(sum && sum->kind() == Term::Kind::sum && !sum->counted_value(), "Expected an integer sum");
    check(count && count->kind() == Term::Kind::count && count->counted_value() == v, "Lost the counted value");
    check(count->array() == a && count->lower() == l && count->upper() == u, "Incorrect aggregate operands");
    check(!Term::match(arrays.size(a)) && !Term::match(l), "Unexpected aggregate");
    auto uf = context.UF.constant("SizedArray.sum", {a->sort(), integer, integer}, integer);
    check(!Term::match(context.apply(uf, {a, l, u})), "Recognized an uninterpreted function by name");
    check(count->prefix(u)->sy_equals(arrays.count(a, zero, u, v)), "Prefix lost the counted value");
    check(sum->prefix(u)->sy_equals(arrays.sum(a, zero, u)), "Incorrect sum prefix");
    auto prefix = count->prefix(u);
    check(Term::match(prefix)->as_prefix_difference() == prefix, "Rewrote a prefix into further prefixes");

    auto outer = context.Int.constant("k"), inner = context.Int.constant("k");
    auto difference = Term::match(arrays.sum(a, outer, inner))->as_prefix_difference();
    auto one = context.Int.value("1")->expr();
    auto singleton = arrays.value(integer, {context.Int.value("3")})->expr();
    auto instance = context.substitute_free_constants(difference, {{a, singleton}, {outer, zero}, {inner, one}});
    check(context.eval(instance)->sy_equals(context.Int.value("3")->expr()), "Conflated same-named range bounds");
  }

  void check_ranges(tf::Context &context, const std::vector<int> &elements) {
    std::vector<tf::Value> values;
    for(auto element: elements) { values.push_back(context.Int.value(std::to_string(element))); }
    const auto &arrays = context.SizedArray;
    auto a = arrays.value(context.Int.sort(), std::move(values))->expr();
    auto number = [&](int n) { return context.Int.value(std::to_string(n))->expr(); };
    auto size = static_cast<int>(elements.size());

    for(int l = -2; l <= size + 2; ++l) {
      for(int u = -2; u <= size + 2; ++u) {
        auto verify = [&](const tf::Expr &expression, int expected) {
          auto term = Term::match(expression);
          check(context.eval(expression)->sy_equals(number(expected)), "Incorrect range aggregate");
          check(context.eval(term->as_prefix_difference())->sy_equals(number(expected)), "Incorrect prefix difference");
          auto step = context.sub(term->prefix(number(u + 1)), term->prefix(number(u)));
          check(context.eval(step)->sy_equals(context.eval(term->contribution(number(u)))), "Incorrect prefix step");
        };
        int sum = 0;
        for(int i = 0; i < size; ++i) {
          if(l <= i && i < u) { sum += elements[i]; }
        }
        verify(arrays.sum(a, number(l), number(u)), sum);
        for(int v: {-2, 0, 3, 7}) {
          int count = 0;
          for(int i = 0; i < size; ++i) {
            if(l <= i && i < u && elements[i] == v) { ++count; }
          }
          verify(arrays.count(a, number(l), number(u), number(v)), count);
        }
      }
    }
  }

  void check_instantiation(tf::Context &context) {
    const auto &arrays = context.SizedArray;
    auto integer = context.Int.sort();
    auto sort = arrays.sort(integer);
    tapis::Predicate predicate(context.UF.constant("P", {sort, sort}, context.Bool.sort()));
    auto a = predicate.parameters()[0], b = predicate.parameters()[1];
    auto i = context.Int.constant("i"), j = context.Int.constant("j");
    auto zero = context.Int.value("0")->expr();
    auto property = [&](const tf::Expr &left, const tf::Expr &right, const tf::Expr &k, const tf::Expr &l) {
      auto value = arrays.select(right, l, zero);
      auto test = context.eq(arrays.count(left, zero, k, value), arrays.sum(right, l, k));
      return context.forall({k}, context.exists({l}, test));
    };
    auto body = property(a, b, i, j);
    check(predicate.accepts_definition(body), "Bound variables escaped an aggregate");
    auto x = arrays.constant("x", integer), y = arrays.constant("y", integer);
    // The free j in this argument must survive the freshening of the existential binder.
    auto updated = arrays.store(y, j, arrays.size(x));
    auto instance = predicate.instantiate(body, predicate.apply({x, updated}));
    auto outer = std::dynamic_pointer_cast<tf::QuantifiedExpr>(instance);
    check(outer && outer->variables().size() == 1, "Missing universal binder");
    auto inner = std::dynamic_pointer_cast<tf::QuantifiedExpr>(outer->formula());
    check(inner && inner->variables().size() == 1 && inner->variables()[0] != j, "Captured the free store index");
    check(instance->sy_equals(property(x, updated, outer->variables()[0], inner->variables()[0])),
          "Substitution changed a bound index or missed a counted value");
  }

  void check_symbolic_count(tf::Context &context) {
    auto a = context.SizedArray.constant("a", context.Int.sort());
    auto v = context.Int.constant("v");
    auto zero = context.Int.value("0")->expr(), one = context.Int.value("1")->expr();
    auto count = context.SizedArray.count(a, zero, one, v);
    auto step = Term::match(count)->contribution(zero);
    auto singleton = context.SizedArray.value(context.Int.sort(), {context.Int.value("-2")});
    for(auto spelling: {"-2", "(- 2)"}) {
      auto target = context.Int.value(spelling);
      check(context.eval(count, {{a, singleton}, {v, target}})->sy_equals(one), "Missed a matching value");
      check(context.eval(step, {{a, singleton}, {v, target}})->sy_equals(one), "Count step depended on spelling");
    }
  }

  void check_endpoint_definitions(tf::Context &context) {
    using tapis::aggregation::bind_endpoints;
    auto a = context.SizedArray.constant("a", context.Int.sort());
    auto size = context.SizedArray.size(a);
    auto q = context.Int.constant("q"), r = context.Int.constant("r"), i = context.Int.constant("i");
    auto zero = context.Int.value("0")->expr(), one = context.Int.value("1")->expr();
    auto sum = context.SizedArray.sum(a, zero, q);
    auto count = context.SizedArray.count(a, zero, q, one);
    auto property = context.And(context.eq(sum, q), context.eq(count, q));
    auto data = context.SizedArray.value(context.Int.sort(), {context.Int.value("1"), context.Int.value("1")});
    for(auto definition: {context.eq(q, context.add(i, one)), context.eq(context.add(i, one), q),
                          context.eq(context.sub(q, i), one), context.eq(context.sub(i, q), context.neg(one)),
                          context.eq(i, context.sub(q, one)), context.eq(context.add(q, context.neg(one)), i)}) {
      auto body = bind_endpoints({{q, size}}, context.And(definition, property));
      for(int index = -2; index <= 2; ++index) {
        auto value = context.eval(body, {{a, data}, {i, context.Int.value(std::to_string(index))}});
        check(value->sy_equals(context.Bool.value(-1 <= index && index <= 1)->expr()),
              "Incorrect endpoint substitution or missing inclusive guard");
      }
    }

    // Choosing an endpoint outside the array would still give a clipped value.
    auto invalid = context.eq(q, context.add(size, one));
    auto clipped = bind_endpoints({{q, size}}, context.And(invalid, context.eq(sum, size)));
    check(context.eval(clipped, {{a, data}})->sy_equals(context.Bool.False()), "Clipping admitted an invalid witness");
    auto empty = context.SizedArray.value(context.Int.sort(), {});
    auto at_zero = bind_endpoints({{q, size}}, context.And(context.eq(q, zero), property));
    check(context.eval(at_zero, {{a, empty}})->sy_equals(context.Bool.True()), "Lost endpoint zero of an empty array");

    auto interval = context.SizedArray.count(a, r, q, one);
    auto chain = context.And({context.eq(q, context.add(r, one)), context.eq(r, i), context.eq(interval, one)});
    auto lifted = bind_endpoints({{q, size}, {r, size}}, chain);
    check(context.eval(lifted, {{a, data}, {i, context.Int.value("1")}})->sy_equals(context.Bool.True()),
          "A chained definition left an endpoint in the interval");
    check(context.eval(lifted, {{a, data}, {i, context.Int.value("2")}})->sy_equals(context.Bool.False()),
          "A chained definition lost an endpoint guard");

    for(auto bounds: {context.And(context.le(q, i), context.le(i, q)), context.And(context.ge(q, i), context.ge(i, q)),
                      context.And({context.le(q, r), context.le(i, q), context.eq(r, i)})}) {
      // On an array of ones the two clipped aggregates agree even for
      // invalid endpoints, so only the retained guards reject these.
      auto body = bind_endpoints({{q, size}, {r, size}}, context.And(bounds, context.eq(sum, count)));
      for(int index = -1; index <= 3; ++index) {
        auto value = context.eval(body, {{a, data}, {i, context.Int.value(std::to_string(index))}});
        check(value->sy_equals(context.Bool.value(0 <= index && index <= 2)->expr()),
              "Failed to eliminate matching bounds or retain their endpoint guard");
      }
    }
  }

  void check_endpoint_scope(tf::Context &context) {
    using tapis::aggregation::bind_endpoints;
    auto q = context.Int.constant("q"), i = context.Int.constant("i");
    auto zero = context.Int.value("0")->expr(), one = context.Int.value("1")->expr();
    auto choose = context.Or(context.And(context.eq(q, i), context.eq(q, one)),
                             context.And(context.eq(zero, q), context.lt(i, zero)));
    auto branch = bind_endpoints({{q, one}}, context.And(context.le(q, i), choose));
    for(int index = -1; index <= 2; ++index) {
      auto value = context.eval(branch, {{i, context.Int.value(std::to_string(index))}});
      check(value->sy_equals(context.Bool.value(index == 1)->expr()), "An equality escaped its path");
    }
    auto cyclic = context.eq(q, context.add(q, one));
    auto nested = context.forall({i}, context.eq(q, i));
    auto j = context.Int.constant("j");
    auto guard = context.lt(zero, j);
    auto independent = context.forall({i}, context.implies(guard, context.And(context.eq(q, j), context.le(i, q))));
    auto lifted = bind_endpoints({{q, one}}, independent);
    auto outer = std::dynamic_pointer_cast<tf::QuantifiedExpr>(lifted);
    check(outer && outer->quantifier() == tf::Quantifier::forall &&
                  lifted->sy_equals(context.forall(
                          {i}, context.implies(guard, context.And(context.And(context.le(zero, j), context.le(j, one)),
                                                                  context.le(i, j))))),
          "An outer endpoint with a uniform definition lost its guarded scope");
    auto distinct = context.And(context.le(q, i), context.le(context.Int.constant("i"), q));
    auto repeated = context.And(context.le(q, i), context.ge(i, q));
    for(auto test: {cyclic, nested, context.Not(context.eq(q, i)), context.le(q, i), distinct, repeated}) {
      auto expected = context.exists({q}, context.And({context.le(zero, q), context.le(q, one), test}));
      check(bind_endpoints({{q, one}}, test)->sy_equals(expected), "Incorrectly eliminated a residual endpoint");
    }
    auto result = bind_endpoints({{q, one}}, context.And(context.eq(q, i), nested));
    auto terms = std::dynamic_pointer_cast<tf::OpAppExpr>(result);
    check(terms && terms->arguments().size() == 3, "Missing endpoint guards");
    auto binder = std::dynamic_pointer_cast<tf::QuantifiedExpr>(terms->arguments()[1]);
    check(binder && binder->variables().front() != i &&
                  binder->formula()->sy_equals(context.eq(i, binder->variables().front())),
          "An inner binder captured the endpoint definition");
    auto unused = context.eq(context.Int.constant("q"), i);
    check(bind_endpoints({{q, zero}}, unused) == unused, "A distinct same-named variable was bound");
  }

} // namespace

int main() {
  tf::Context context;
  check_terms(context);
  check_ranges(context, {});
  check_ranges(context, {0});
  check_ranges(context, {-2, 0, 3, -2, 0});
  check_instantiation(context);
  check_symbolic_count(context);
  check_endpoint_definitions(context);
  check_endpoint_scope(context);
}
