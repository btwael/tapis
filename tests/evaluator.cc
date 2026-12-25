//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include <memory>
#include <stdexcept>
#include <string>
#include "termface/core/context.hh"
#include "termface/core/model.hh"
#include "tapis/aggregation/evaluator.hh"

namespace {

  namespace tf = termface::core;
  using tapis::aggregation::Evaluator;

  void check(bool result, const char *description) {
    if(!result) { throw std::runtime_error(description); }
  }

  tf::Value model(const tf::Expr &index, const tf::Expr &body) {
    auto &context = index->context();
    auto sort = std::dynamic_pointer_cast<tf::ArraySort>(context.Array.sort(index->sort(), body->sort()));
    auto state = std::make_shared<tf::ModelState>(context);
    auto id = state->reserve_array(context.constant("array", sort), sort);
    state->define_array(id, index, body);
    return state->array(id);
  }

  template<typename Read>
  void check_intervals(const tf::Value &array, Read read) {
    auto &context = array->context();
    auto number = [&](int n) { return context.Int.value(std::to_string(n)); };
    Evaluator evaluator(array);
    auto l = context.Int.constant("l"), u = context.Int.constant("u"), v = context.Int.constant("v");
    auto sum = evaluator.aggregate(l, u);
    auto count = evaluator.aggregate(l, u, v);
    for(int i = -4; i <= 4; ++i) {
      for(int j = -4; j <= 4; ++j) {
        auto first = number(i), end = number(j);
        int total = 0;
        for(int k = i; k < j; ++k) { total += read(k); }
        check(evaluator.value(first, end)->equals(number(total)), "Incorrect sum");
        auto result = context.eval(sum, {{l, first}, {u, end}});
        check(result->sy_equals(number(total)->expr()), "Incorrect symbolic sum");
        for(int target: {-2, 0, 3}) {
          int hits = 0;
          for(int k = i; k < j; ++k) { hits += read(k) == target; }
          check(evaluator.value(first, end, number(target))->equals(number(hits)), "Incorrect count");
          result = context.eval(count, {{l, first}, {u, end}, {v, number(target)}});
          check(result->sy_equals(number(hits)->expr()), "Incorrect symbolic count");
        }
      }
    }
  }

  void check_stores(tf::Context &context) {
    auto number = [&](int n) { return context.Int.value(std::to_string(n))->expr(); };
    auto array = context.Array.constant(context.Int.sort(), number(3));
    array = context.store(array, number(-2), number(7));
    array = context.store(array, number(-2), number(0));
    array = context.store(array, number(1), number(-2));
    auto value = std::dynamic_pointer_cast<tf::Literal>(context.eval(array))->value();
    check_intervals(value, [](int i) { return i == -2 ? 0 : i == 1 ? -2 : 3; });

    Evaluator evaluator(value);
    auto l = context.Int.value("-100000000000000000000"), u = context.Int.value("100000000000000000000");
    check(evaluator.value(l, u)->equals(context.Int.value("599999999999999999992")), "Sum overflow");
    check(evaluator.value(l, u, context.Int.value("3"))->equals(context.Int.value("199999999999999999998")),
          "Count overflow");
  }

  void check_models(tf::Context &context) {
    auto number = [&](int n) { return context.Int.value(std::to_string(n))->expr(); };
    auto i = context.Int.constant("i");
    auto inside = context.And(context.le(number(-2), i), context.gt(number(2), i));
    auto body = context.ite(inside, context.ite(context.distinct(i, number(0)), number(3), number(0)), number(-2));
    check_intervals(model(i, body), [](int k) { return k < -2 || k >= 2 ? -2 : k ? 3 : 0; });

    Evaluator identity(model(i, i));
    check(identity.value(context.Int.value("-3"), context.Int.value("3"))->equals(context.Int.value("-3")),
          "Lost the concrete interpretation of a nonconstant model");
    try {
      identity.aggregate(number(0), i);
    } catch(const tf::ModelEvaluationError &) { return; }
    throw std::runtime_error("Used a finite sample to approximate an unsupported model");
  }

} // namespace

int main() {
  tf::Context context;
  check_stores(context);
  check_models(context);
}
