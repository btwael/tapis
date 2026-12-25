//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include "termface/solvers/z3/solver.hh"
#include "tapis/aggregation/encoding.hh"
#include "tapis/quantifier.hh"
#include "tapis/ice/teacher/teacher.hh"
#include "tapis/options.hh"
#include "tapis/validation.hh"

namespace {

  namespace tf = termface::core;
  namespace ice = tapis::ice;

  void check(bool result, const char *description) {
    if(!result) { throw std::runtime_error(description); }
  }

  bool has_quantifier(const tf::Expr &expression, std::optional<tf::Quantifier> kind = std::nullopt) {
    if(auto quantified = std::dynamic_pointer_cast<tf::QuantifiedExpr>(expression)) {
      return !kind || quantified->quantifier() == *kind || has_quantifier(quantified->formula(), kind);
    }
    if(auto app = std::dynamic_pointer_cast<tf::AppExpr>(expression)) {
      for(const auto &argument: app->arguments()) {
        if(has_quantifier(argument, kind)) { return true; }
      }
    }
    return false;
  }

  //*-- CountingSolver
  class CountingSolver: public termface::solvers::z3::Solver {
  public:
    using Solver::add;
    using Solver::check;
    using Solver::Solver;

    unsigned unknowns = 0;
    unsigned witnesses = 0;
    bool fail_model = false;
    mutable unsigned models = 0;
    tf::Expr last_assertion;

    //*- methods

    void add(tf::Expr formula) override {
      last_assertion = formula;
      Solver::add(std::move(formula));
    }

    // Count only clause checks. Zero preferences use the assumptions overload.
    tf::CheckResult check() override {
      if(unknowns) {
        --unknowns;
        return tf::CheckResult::unknown;
      }
      auto result = Solver::check();
      if(result == tf::CheckResult::sat) { ++witnesses; }
      return result;
    }

    tf::Model model() const override {
      ++models;
      if(fail_model) { throw tf::ModelEvaluationError("Model unavailable"); }
      return Solver::model();
    }
  };

  void check_search() {
    tf::Context context;
    auto a = context.SizedArray.constant("a", context.Int.sort());
    auto zero = context.Int.value("0")->expr();
    auto three = context.Int.value("3");
    auto guard = context.eq(context.SizedArray.size(a), context.Int.value("4")->expr());
    for(unsigned i = 0; i < 4; ++i) {
      auto cell = context.SizedArray.select(a, context.Int.value(std::to_string(i))->expr(), zero);
      guard = context.And(guard, context.eq(cell, three->expr()));
    }
    tapis::Predicate p(context.UF.constant("P", {a->sort()}, context.Bool.sort()));
    tapis::Assertion fact(tapis::CHCClause{{a}, guard, {}, p.apply({a})});
    tapis::Problem problem(context, {p}, {fact});
    auto predicate = &problem.predicates().front();

    auto run = [&](unsigned long initial_bound, unsigned witnesses) {
      z3::context z3_context;
      ice::DatapointManager points(z3_context);
      auto solver = std::make_unique<CountingSolver>(context);
      auto &counts = *solver;
      ice::Teacher teacher(problem, points, std::move(solver), initial_bound);
      auto result = teacher.check({{predicate, {predicate, context.Bool.False()}}});
      const auto &examples = std::get<ice::DatapointConstraints>(result);
      check(examples.size() == 1, "Lost a witness requiring both bounds to grow");
      auto expected = context.SizedArray.value(context.Int.sort(), {three, three, three, three});
      check(examples.front()->datapoints().front()->values().at(predicate->parameters()[0])->equals(expected),
            "Decoded the wrong array after widening");
      check(counts.witnesses == witnesses && counts.models == 1,
            "Repeated a probe, extracted a probe model or leaked bounds");
    };

    // One unbounded witness, one length-only witness, one returned sample.
    // A second teacher must start with its own length and element bounds.
    run(0, 3);
    run(0, 3);
    run(3, 2);
    run(std::numeric_limits<unsigned long>::max(), 2);
    auto &bound_values = tapis::get_options().ice.qdt.bounded_data_values;
    bound_values = false;
    run(0, 2);
    bound_values = true;
  }

  void check_native_arrays() {
    tf::Context context;
    auto integer = context.Int.sort();
    auto a = context.Array.constant("a", integer, integer);
    auto negative = context.Int.value("-13"), far = context.Int.value("1000");
    auto one = context.Int.value("1"), two = context.Int.value("2");
    auto guard = context.eq(context.select(a, far->expr()), two->expr());
    auto updated = context.store(a, negative->expr(), one->expr());
    tapis::Predicate p(context.UF.constant("P", {a->sort()}, context.Bool.sort()));
    tapis::Assertion fact(tapis::CHCClause{{a}, guard, {}, p.apply({updated})});
    tapis::Problem problem(context, {p}, {fact});
    auto predicate = &problem.predicates().front();
    auto parameter = predicate->parameters()[0];

    z3::context z3_context;
    ice::DatapointManager points(z3_context);
    auto solver = std::make_unique<CountingSolver>(context);
    auto &counts = *solver;
    ice::Teacher teacher(problem, points, std::move(solver));
    auto result = teacher.check({{predicate, {predicate, context.Bool.False()}}});
    const auto &examples = std::get<ice::DatapointConstraints>(result);
    auto value = examples.at(0)->datapoints().at(0)->values().at(parameter);
    auto array = std::dynamic_pointer_cast<tf::ArrayValue>(value);
    check(array && array->select(negative)->equals(one) && array->select(far)->equals(two),
          "A native counterexample lost its update or a distant read");

    auto k = context.Int.constant("k");
    auto cell = context.select(parameter, k);
    auto witness = context.exists({k}, context.And(context.eq(k, negative->expr()), context.eq(cell, one->expr())));
    check(std::holds_alternative<ice::Valid>(teacher.check({{predicate, {predicate, witness}}})),
          "Lost a negative existential witness");
    check(counts.models == 1 && counts.witnesses == 1, "Repeated an unbounded native search");
    counts.unknowns = 1;
    check(std::holds_alternative<tapis::Unknown>(teacher.check({{predicate, {predicate, witness}}})),
          "Accepted an inconclusive native search");
  }

  void check_mixed_array_sorts() {
    tf::Context context;
    auto a = context.Array.constant("a", context.Int.sort(), context.Bool.sort());
    auto b = context.SizedArray.constant("b", context.Int.sort());
    auto negative = context.Int.value("-1")->expr();
    auto guard = context.select(a, negative);
    tapis::Predicate p(context.UF.constant("P", {a->sort(), b->sort()}, context.Bool.sort()));
    auto atom = p.apply({a, b});
    tapis::CHCClause fact{{a, b}, guard, {}, atom};
    tapis::CHCClause query{{a, b}, guard, {atom}, context.Bool.False()};
    tapis::Problem problem(context, {p}, {tapis::Assertion(fact), tapis::Assertion(query)});
    auto predicate = &problem.predicates().front();
    auto k = context.Int.constant("k");
    auto hit = context.And(context.eq(k, negative), context.select(predicate->parameters()[0], k));
    ice::Hypothesis yes{{predicate, {predicate, context.exists({k}, hit), true}}};
    ice::Hypothesis no{{predicate, {predicate, context.forall({k}, context.Not(hit)), true}}};
    ice::SearchBounds bounds{2, 1};
    CountingSolver solver(context);
    for(auto mode: {ice::QueryMode::bounded_values, ice::QueryMode::bounded_size, ice::QueryMode::unbounded}) {
      check(ice::ClauseQuery(problem, yes, bounds, solver).check(fact, mode) == tf::CheckResult::unsat,
            "A length bound restricted a native index in a clause head");
      check(ice::ClauseQuery(problem, no, bounds, solver).check(query, mode) == tf::CheckResult::unsat,
            "A length bound restricted a native index in a clause body");
    }
  }

  void check_array_identity() {
    tf::Context context;
    auto integer = context.Int.sort();
    auto sort = std::static_pointer_cast<tf::ArraySort>(context.Array.sort(integer, integer));
    auto index = context.Int.constant("i");
    auto zero = context.Int.value("0")->expr(), far = context.Int.value("1000")->expr();
    auto saved = [&](tf::Expr body) {
      auto state = std::make_shared<tf::ModelState>(context);
      auto id = state->reserve_array(context.fresh_constant("a", sort), sort);
      state->define_array(id, index, std::move(body));
      return state->array(id);
    };
    // Distinct model states and distinct definitions can describe the same
    // total function. Changing a single distant cell must still be detected.
    auto identity = saved(index);
    auto equivalent = saved(context.ite(context.eq(index, far), far, index));
    auto different = saved(context.ite(context.eq(index, far), zero, index));
    tapis::Predicate p(context.UF.constant("P", {sort}, context.Bool.sort()));
    z3::context z3_context;
    ice::DatapointManager points(z3_context);
    auto first = points.get_concrete_datapoint(&p, {identity});
    auto second = points.get_concrete_datapoint(&p, {equivalent});
    auto third = points.get_concrete_datapoint(&p, {different});
    check(first == second && first != third && points.size() == 2, "Incorrect extensional datapoint identity");
    ice::DatapointSet sample(z3_context);
    check(!sample.add_constraints({points.get_implication({}, first), points.get_implication({second}, nullptr)}),
          "Contradictory labels for equal native arrays remained consistent");
    try {
      points.get_concrete_datapoint(&p, {saved(context.Int.constant("undetermined"))});
      throw std::runtime_error("Accepted an open array interpretation");
    } catch(const tf::ModelEvaluationError &) {}
  }

  void check_aggregate_lemmas() {
    tf::Context context;
    termface::solvers::z3::Solver solver(context);
    solver.set_timeout(3000);
    auto a = context.SizedArray.constant("a", context.Int.sort());
    auto n = context.SizedArray.size(a);
    auto zero = context.Int.value("0")->expr(), two = context.Int.value("2")->expr();
    auto k = context.Int.constant("k");
    auto inside = context.And(context.le(zero, k), context.lt(k, n));
    auto cell = context.SizedArray.select(a, k, zero);
    auto uniform = context.forall({k}, context.implies(inside, context.eq(cell, two)));
    auto sum = context.SizedArray.sum(a, context.neg(two), context.add(n, two));
    auto count = context.SizedArray.count(a, zero, n, two);
    auto expected = context.And(context.eq(sum, context.mul(two, n)), context.eq(count, n));
    auto violation = context.And(uniform, context.Not(expected));
    check(tapis::aggregation::check(solver, violation) == tf::CheckResult::unsat,
          "Constant-segment lemmas failed for a symbolic array length");
    solver.reset();
    auto different = context.And({context.eq(n, two), context.Not(uniform), context.Not(expected)});
    check(tapis::aggregation::check(solver, different) == tf::CheckResult::sat,
          "An equality under a negated quantifier was assumed unconditionally");
    solver.reset();
    // The final endpoint equation alone cannot determine both cells. A
    // satisfying relaxed assignment must be checked against exact prefixes.
    auto z0 = context.eq(context.SizedArray.select(a, zero, zero), zero);
    auto z1 = context.eq(context.SizedArray.select(a, context.Int.value("1")->expr(), zero), zero);
    auto mismatch = context.And({context.eq(n, two), z0, z1, context.Not(context.eq(sum, zero))});
    unsigned long queries = 0;
    check(tapis::aggregation::check(solver, mismatch, &queries) == tf::CheckResult::unsat && queries == 2,
          "A relaxed model was used as a counterexample");
  }

  void check_aggregate_induction(bool count) {
    tf::Context context;
    const auto &arrays = context.SizedArray;
    auto integer = context.Int.sort();
    auto zero = context.Int.value("0")->expr(), one = context.Int.value("1")->expr();
    auto a = arrays.constant("a", integer);
    auto i = context.Int.constant("i"), total = context.Int.constant("total"), v = context.Int.constant("v");
    auto aggregate = [&](const tf::Expr &array, const tf::Expr &end, const tf::Expr &value) {
      return count ? arrays.count(array, zero, end, value) : arrays.sum(array, zero, end);
    };
    tapis::Predicate p(context.UF.constant("P", {a->sort(), integer, integer, integer}, context.Bool.sort()));
    auto atom = p.apply({a, i, total, v});
    auto cell = arrays.select(a, i, zero);
    auto delta = count ? context.ite(context.eq(cell, v), one, zero) : cell;
    auto guard = context.And(context.le(zero, i), context.lt(i, arrays.size(a)));
    auto next = p.apply({a, context.add(i, one), context.add(total, delta), v});
    auto mismatch = context.Not(context.eq(total, aggregate(a, arrays.size(a), v)));
    auto exit = context.And(context.eq(i, arrays.size(a)), mismatch);
    tapis::Assertion fact(tapis::CHCClause{{a, v}, context.Bool.True(), {}, p.apply({a, zero, zero, v})});
    tapis::Assertion step(tapis::CHCClause{{a, i, total, v}, guard, {atom}, next});
    tapis::Assertion query(tapis::CHCClause{{a, i, total, v}, exit, {atom}, context.Bool.False()});
    tapis::Problem problem(context, {p}, {fact, step, query});
    auto predicate = &problem.predicates().front();
    const auto &args = predicate->parameters();
    auto correct = context.eq(args[2], aggregate(args[0], args[1], args[3]));
    auto off_by_one = context.eq(args[2], aggregate(args[0], context.sub(args[1], one), args[3]));

    z3::context z3_context;
    ice::DatapointManager points(z3_context);
    auto solver = std::make_unique<CountingSolver>(context);
    solver->set_timeout(3000);
    ice::Teacher teacher(problem, points, std::move(solver), 1);
    check(std::holds_alternative<ice::Valid>(teacher.check({{predicate, {predicate, correct}}})),
          "Teacher failed to prove the prefix recurrence");
    check(tapis::validate_solution(problem, {{predicate->symbol(), correct}}, 3000) == tapis::Validation::valid,
          "Validation failed to prove the prefix recurrence");
    auto result = teacher.check({{predicate, {predicate, off_by_one}}});
    check(!std::get<ice::DatapointConstraints>(result).empty(), "Missing counterexample to a short prefix");
    check(tapis::validate_solution(problem, {{predicate->symbol(), off_by_one}}, 3000) == tapis::Validation::invalid,
          "Validation missed a short prefix");
  }

  void check_aggregate_widening() {
    tf::Context context;
    auto a = context.SizedArray.constant("a", context.Int.sort());
    auto zero = context.Int.value("0");
    auto two = context.Int.value("2")->expr(), three = context.Int.value("3")->expr();
    tapis::Predicate p(context.UF.constant("P", {a->sort()}, context.Bool.sort()));
    tapis::Assertion fact(tapis::CHCClause{{a}, context.Bool.True(), {}, p.apply({a})});
    tapis::Problem problem(context, {p}, {fact});
    auto predicate = &problem.predicates().front();
    auto array = predicate->parameters()[0];
    // The clipped prefix cannot contain three zeros at the initial length bound of two.
    auto count = context.SizedArray.count(array, zero->expr(), three, zero->expr());
    auto candidate = context.le(count, two);
    z3::context z3_context;
    ice::DatapointManager points(z3_context);
    ice::Teacher teacher(problem, points);
    auto result = teacher.check({{predicate, {predicate, candidate}}});
    const auto &examples = std::get<ice::DatapointConstraints>(result);
    auto expected = context.SizedArray.value(context.Int.sort(), {zero, zero, zero});
    check(examples.size() == 1 && examples.front()->datapoints().front()->values().at(array)->equals(expected),
          "Failed to widen the count counterexample to three zeros");
  }

  void check_quantified_prefix() {
    tf::Context context;
    const auto &arrays = context.SizedArray;
    auto a = arrays.constant("a", context.Int.sort()), b = arrays.constant("b", context.Int.sort());
    auto zero = context.Int.value("0")->expr(), one = context.Int.value("1")->expr();
    auto two = context.Int.value("2")->expr();
    auto guard = context.And({context.eq(arrays.size(a), two), context.eq(arrays.size(b), two),
                              context.eq(arrays.select(b, zero, zero), zero),
                              context.eq(arrays.select(b, one, zero), arrays.select(a, zero, zero))});
    tapis::Predicate p(context.UF.constant("P", {a->sort(), b->sort()}, context.Bool.sort()));
    tapis::Assertion fact(tapis::CHCClause{{a, b}, guard, {}, p.apply({a, b})});
    tapis::Problem problem(context, {p}, {fact});
    auto predicate = &problem.predicates().front();
    const auto &args = predicate->parameters();
    auto k = context.Int.constant("k");
    auto domain = context.And(context.le(zero, k), context.lt(k, predicate->length(1)));
    auto prefix = context.eq(arrays.select(args[1], k, zero), arrays.sum(args[0], zero, k));
    auto body = context.forall({k}, context.implies(domain, prefix));
    z3::context z3_context;
    ice::DatapointManager points(z3_context);
    ice::Teacher teacher(problem, points, 1);
    check(std::holds_alternative<ice::Valid>(teacher.check({{predicate, {predicate, body, true}}})),
          "Teacher lost the quantified prefix bound");
    check(tapis::validate_solution(problem, {{predicate->symbol(), body}}, 3000) == tapis::Validation::valid,
          "Validation lost the quantified prefix bound");
  }

  void check_nonlinear_clause() {
    tf::Context context;
    tapis::Predicate p(context.UF.constant("P", {context.Int.sort()}, context.Bool.sort()));
    auto zero = context.Int.value("0"), one = context.Int.value("1"), two = context.Int.value("2");
    auto left = p.apply({zero->expr()}), right = p.apply({one->expr()});
    tapis::Assertion step(tapis::CHCClause{{}, context.Bool.True(), {left, right}, p.apply({two->expr()})});
    tapis::Problem problem(context, {p}, {step});
    auto predicate = &problem.predicates().front();
    auto candidate = context.lt(predicate->parameters()[0], two->expr());
    z3::context z3_context;
    ice::DatapointManager points(z3_context);
    ice::Teacher teacher(problem, points);
    auto result = teacher.check({{predicate, {predicate, candidate}}});
    auto expected = points.get_implication(
            {points.get_concrete_datapoint(predicate, {zero}), points.get_concrete_datapoint(predicate, {one})},
            points.get_concrete_datapoint(predicate, {two}));
    check(std::get<ice::DatapointConstraints>(result) == ice::DatapointConstraints{expected},
          "Lost a Horn antecedent or reversed the implication");
  }

  void check_unknown() {
    tf::Context context;
    auto p = context.Bool.constant("P"), q = context.Bool.constant("Q");
    tapis::Assertion first(tapis::CHCClause{{}, context.Bool.True(), {}, p});
    tapis::Assertion second(tapis::CHCClause{{}, context.Bool.True(), {}, q});
    tapis::Problem problem(context, {tapis::Predicate(p), tapis::Predicate(q)}, {first, second});
    ice::Hypothesis hypothesis;
    for(const auto &predicate: problem.predicates()) {
      hypothesis.emplace(&predicate, ice::LambdaDefinition(&predicate, context.Bool.False()));
    }

    z3::context z3_context;
    ice::DatapointManager points(z3_context);
    auto solver = std::make_unique<CountingSolver>(context);
    auto &counts = *solver;
    ice::Teacher teacher(problem, points, std::move(solver));
    auto &batch = tapis::get_options().ice.teacher.multiple_counterexamples;
    batch = true;
    counts.unknowns = 1;
    auto result = teacher.check(hypothesis);
    const auto &examples = std::get<ice::DatapointConstraints>(result);
    check(examples.size() == 1 && examples.front()->datapoints().front()->predicate() == &problem.predicate_of(q),
          "An inconclusive clause hid another clause's counterexample");
    counts.unknowns = 10;
    check(std::holds_alternative<tapis::Unknown>(teacher.check(hypothesis)), "Accepted an inconclusive hypothesis");
    counts.unknowns = 0;
    counts.fail_model = true;
    check(std::holds_alternative<tapis::Unknown>(teacher.check(hypothesis)), "Accepted an unreadable model");
    counts.fail_model = false;
    check(std::get<ice::DatapointConstraints>(teacher.check(hypothesis)).size() == 2,
          "Solver scope leaked after a failed extraction");
    batch = false;
  }

  void check_guarded_antecedent() {
    tf::Context context;
    auto a = context.SizedArray.constant("a", context.Int.sort());
    auto zero = context.Int.value("0")->expr(), one = context.Int.value("1")->expr();
    auto guard = context.And({context.eq(context.SizedArray.size(a), context.Int.value("2")->expr()),
                              context.eq(context.SizedArray.select(a, zero, zero), one),
                              context.eq(context.SizedArray.select(a, one, zero), zero)});
    tapis::Predicate p(context.UF.constant("P", {a->sort()}, context.Bool.sort()));
    tapis::Assertion query(tapis::CHCClause{{a}, guard, {p.apply({a})}, context.Bool.False()});
    tapis::Problem problem(context, {p}, {query});
    auto predicate = &problem.predicates().front();
    tapis::QuantifierManager indices(problem, 2);
    auto left = indices.quantifiers(predicate)[0]->accessor;
    auto right = indices.quantifiers(predicate)[1]->accessor;
    ice::LambdaDefinition ascending(predicate, indices.quantify(predicate, context.le(left, right)), true);
    ice::LambdaDefinition descending(predicate, indices.quantify(predicate, context.ge(left, right)), true);
    check(!ascending.bounded_body(16)->is_quantified() && ascending.bounded_body(17) == ascending.body(),
          "Ignored the 256-instance expansion limit");
    z3::context z3_context;
    ice::DatapointManager points(z3_context);
    ice::Teacher teacher(problem, points);
    check(std::holds_alternative<ice::Valid>(teacher.check({{predicate, ascending}})),
          "The array [1, 0] satisfied the ascending antecedent");
    auto result = teacher.check({{predicate, descending}});
    check(std::get<ice::DatapointConstraints>(result).size() == 1, "Reused an expansion from a previous hypothesis");
  }

  void check_existential_head() {
    tf::Context context;
    auto a = context.SizedArray.constant("a", context.Int.sort());
    auto zero = context.Int.value("0")->expr(), one = context.Int.value("1")->expr();
    auto two = context.Int.value("2")->expr();
    tapis::Predicate p(context.UF.constant("P", {a->sort()}, context.Bool.sort()));
    auto atom = p.apply({a});
    auto fact = [&](const tf::Expr &length) {
      auto guard = context.And({context.eq(context.SizedArray.size(a), length),
                                context.eq(context.SizedArray.select(a, zero, zero), one),
                                context.eq(context.SizedArray.select(a, one, zero), zero)});
      return tapis::CHCClause{{a}, guard, {}, atom};
    };
    // Both guards read zero at index 1. Only the longer array has a witness there.
    auto present = fact(two), absent = fact(one);
    tapis::Problem problem(context, {p}, {tapis::Assertion(present), tapis::Assertion(absent)});
    auto predicate = &problem.predicates().front();
    auto k = context.Int.constant("k");
    auto cell = context.SizedArray.select(predicate->parameters()[0], k, zero);
    auto body = context.exists(
            {k}, context.And({context.le(zero, k), context.lt(k, predicate->length(0)), context.eq(cell, zero)}));
    ice::LambdaDefinition definition(predicate, body, true);
    check(!definition.bounded_body(2)->is_quantified() && definition.bounded_body(257) == body,
          "Unexpected existential expansion limit");
    check(ice::LambdaDefinition(predicate, body).bounded_body(2) == body && definition.bounded_body(0) == body,
          "Expanded an existential without a certified bound");

    CountingSolver solver(context);
    ice::SearchBounds bounds{2, 1};
    ice::Hypothesis hypothesis{{predicate, definition}};
    ice::ClauseQuery query(problem, hypothesis, bounds, solver);
    for(auto mode: {ice::QueryMode::bounded_values, ice::QueryMode::bounded_size, ice::QueryMode::unbounded}) {
      check(query.check(present, mode) == tf::CheckResult::unsat, "Missed a witness at the last valid index");
      check(has_quantifier(solver.last_assertion) == (mode == ice::QueryMode::unbounded),
            "Expanded the existential head in the wrong search mode");
      check(query.check(absent, mode) == tf::CheckResult::sat, "Accepted an out-of-bounds existential witness");
    }
  }

  void check_aggregate_endpoints() {
    tf::Context context;
    const auto &arrays = context.SizedArray;
    auto a = arrays.constant("a", context.Int.sort());
    auto zero = context.Int.value("0")->expr(), one = context.Int.value("1")->expr();
    auto two = context.Int.value("2")->expr();
    auto guard = context.And({context.eq(arrays.size(a), two), context.eq(arrays.select(a, zero, zero), one),
                              context.eq(arrays.select(a, one, zero), one)});
    tapis::Predicate p(context.UF.constant("P", {a->sort()}, context.Bool.sort()));
    auto atom = p.apply({a});
    tapis::CHCClause fact{{a}, guard, {}, atom};
    tapis::CHCClause property{{a}, guard, {atom}, context.Bool.False()};
    tapis::CHCClause empty{{a}, context.eq(arrays.size(a), zero), {}, atom};
    tapis::Problem problem(context, {p}, {tapis::Assertion(fact), tapis::Assertion(property), tapis::Assertion(empty)});
    auto predicate = &problem.predicates().front();
    auto array = predicate->parameters()[0], length = predicate->length(0);
    auto q = context.Int.constant("q"), k = context.Int.constant("k");
    auto endpoint = [&](const tf::Expr &test) {
      return context.exists({q}, context.And({context.le(zero, q), context.le(q, length), test}));
    };
    auto indices = context.And(context.le(zero, k), context.lt(k, length));
    ice::SearchBounds bounds{2, 1};
    CountingSolver solver(context);
    auto value = context.Int.value("1");
    auto literal = arrays.value(context.Int.sort(), {value, value, value})->expr();
    auto last = endpoint(context.And(context.eq(q, two), context.lt(q, arrays.size(literal))));
    ice::Hypothesis at_limit{{predicate, ice::LambdaDefinition(predicate, last, true)}};
    ice::ClauseQuery limit_query(problem, at_limit, bounds, solver);
    check(limit_query.check(fact, ice::QueryMode::bounded_size) == tf::CheckResult::unsat,
          "Treated a comparison with an array literal as an element guard");
    for(auto prefix: {arrays.sum(array, zero, q), arrays.count(array, zero, q, one)}) {
      // On [1, 1], only q = 2 works. On [], q = 0 still works.
      auto full = endpoint(context.eq(prefix, length));
      auto nested = context.forall({k}, context.implies(indices, endpoint(context.gt(prefix, k))));
      auto mixed = context.And(full, nested);
      ice::LambdaDefinition definition(predicate, mixed, true);
      check(!has_quantifier(definition.bounded_body(2)), "Failed to expand a nested endpoint");
      check(has_quantifier(definition.bounded_body(16)), "Overlooked the inclusive endpoint in the expansion limit");
      ice::Hypothesis hypothesis{{predicate, definition}};
      ice::ClauseQuery query(problem, hypothesis, bounds, solver);
      for(auto mode: {ice::QueryMode::bounded_values, ice::QueryMode::bounded_size}) {
        check(query.check(fact, mode) == tf::CheckResult::unsat, "Lost the endpoint equal to the array length");
        check(!has_quantifier(solver.last_assertion, tf::Quantifier::exists), "Retained a bounded head endpoint");
        check(query.check(property, mode) == tf::CheckResult::sat, "Lost the endpoint in a clause body");
        check(query.check(empty, mode) == tf::CheckResult::unsat, "Omitted the empty prefix of an empty array");
      }
    }
  }

  void check_mixed_predicate() {
    tf::Context context;
    auto a = context.SizedArray.constant("a", context.Int.sort());
    auto zero = context.Int.value("0")->expr(), one = context.Int.value("1")->expr();
    tapis::Predicate p(context.UF.constant("P", {a->sort()}, context.Bool.sort()));
    auto atom = p.apply({a});
    // On [1], all cells are positive and there is no zero. The fallback at
    // index 1 must not satisfy the existential or disprove the universal.
    auto guard = context.And(context.eq(context.SizedArray.size(a), one),
                             context.eq(context.SizedArray.select(a, zero, zero), one));
    tapis::CHCClause fact{{a}, guard, {}, atom};
    tapis::CHCClause property{{a}, guard, {atom}, context.Bool.False()};
    tapis::Problem problem(context, {p}, {tapis::Assertion(fact), tapis::Assertion(property)});
    auto predicate = &problem.predicates().front();
    tapis::QuantifierManager indices(problem, 1);
    auto cell = indices.quantifiers(predicate).front()->accessor;
    auto positive = indices.quantify(predicate, context.lt(zero, cell));
    auto witness = indices.quantify(predicate, context.eq(cell, zero), tf::Quantifier::exists);
    CountingSolver solver(context);
    ice::SearchBounds bounds{2, 1};
    for(bool conjunction: {true, false}) {
      auto body = conjunction ? context.And(positive, witness) : context.Or(positive, witness);
      ice::LambdaDefinition definition(predicate, body, true);
      check(!has_quantifier(definition.bounded_body(2)), "Failed to expand both guarded components");
      check(ice::LambdaDefinition(predicate, body).bounded_body(2) == body,
            "Expanded a composition without certified guards");
      ice::Hypothesis hypothesis{{predicate, definition}};
      ice::ClauseQuery query(problem, hypothesis, bounds, solver);
      for(auto mode: {ice::QueryMode::bounded_values, ice::QueryMode::bounded_size, ice::QueryMode::unbounded}) {
        bool unbounded = mode == ice::QueryMode::unbounded;
        check(query.check(fact, mode) == (conjunction ? tf::CheckResult::sat : tf::CheckResult::unsat),
              "Incorrect mixed predicate in a clause head");
        check(has_quantifier(solver.last_assertion, tf::Quantifier::forall) &&
                      has_quantifier(solver.last_assertion, tf::Quantifier::exists) == unbounded,
              "Expanded the wrong head component");
        check(query.check(property, mode) == (conjunction ? tf::CheckResult::unsat : tf::CheckResult::sat),
              "Incorrect mixed predicate in a clause body");
        check(has_quantifier(solver.last_assertion, tf::Quantifier::exists) &&
                      has_quantifier(solver.last_assertion, tf::Quantifier::forall) == unbounded,
              "Reused the head expansion for an antecedent");
      }
    }
  }

  void check_alternation() {
    tf::Context context;
    auto a = context.SizedArray.constant("a", context.Int.sort());
    auto zero = context.Int.value("0")->expr();
    auto guard = context.eq(context.SizedArray.size(a), context.Int.value("2")->expr());
    tapis::Predicate p(context.UF.constant("P", {a->sort()}, context.Bool.sort()));
    auto atom = p.apply({a});
    tapis::CHCClause fact{{a}, guard, {}, atom};
    tapis::CHCClause property{{a}, guard, {atom}, context.Bool.False()};
    tapis::Problem problem(context, {p}, {tapis::Assertion(fact), tapis::Assertion(property)});
    auto predicate = &problem.predicates().front();
    auto i = context.Int.constant("i"), j = context.Int.constant("j");
    auto bind = [&](bool universal, const tf::Expr &index, const tf::Expr &matrix) {
      auto domain = context.And(context.le(zero, index), context.lt(index, predicate->length(0)));
      return universal ? context.forall({index}, context.implies(domain, matrix))
                       : context.exists({index}, context.And(domain, matrix));
    };

    // Each index can equal itself, but no one index can equal both 0 and 1.
    auto equal = context.eq(i, j);
    CountingSolver solver(context);
    ice::SearchBounds bounds{2, 1};
    for(bool forall_first: {true, false}) {
      auto body = bind(forall_first, i, bind(!forall_first, j, equal));
      ice::LambdaDefinition definition(predicate, body, true);
      check(!has_quantifier(definition.bounded_body(16)) && has_quantifier(definition.bounded_body(17)),
            "Ignored the Cartesian expansion limit across blocks");
      for(auto kind: {tf::Quantifier::forall, tf::Quantifier::exists}) {
        auto expanded = definition.bounded_body(2, kind);
        check(predicate->accepts_definition(expanded) && !has_quantifier(expanded, kind),
              "A nested expansion left a free index or retained the selected binder");
      }

      ice::Hypothesis hypothesis{{predicate, definition}};
      ice::ClauseQuery query(problem, hypothesis, bounds, solver);
      for(auto mode: {ice::QueryMode::bounded_values, ice::QueryMode::bounded_size, ice::QueryMode::unbounded}) {
        bool unbounded = mode == ice::QueryMode::unbounded;
        check(query.check(fact, mode) == (forall_first ? tf::CheckResult::unsat : tf::CheckResult::sat),
              "Lost a nested dependency in a clause head");
        check(has_quantifier(solver.last_assertion, tf::Quantifier::forall) &&
                      has_quantifier(solver.last_assertion, tf::Quantifier::exists) == unbounded,
              "Expanded the wrong head binder");
        check(query.check(property, mode) == (forall_first ? tf::CheckResult::sat : tf::CheckResult::unsat),
              "Lost a nested dependency in a clause body");
        check(has_quantifier(solver.last_assertion, tf::Quantifier::exists) &&
                      has_quantifier(solver.last_assertion, tf::Quantifier::forall) == unbounded,
              "Expanded the wrong antecedent binder");
      }
    }
  }

} // namespace

int main() {
  check_search();
  check_native_arrays();
  check_mixed_array_sorts();
  check_array_identity();
  check_aggregate_induction(false);
  check_aggregate_induction(true);
  check_aggregate_lemmas();
  check_aggregate_widening();
  check_quantified_prefix();
  check_nonlinear_clause();
  check_unknown();
  check_guarded_antecedent();
  check_existential_head();
  check_aggregate_endpoints();
  check_mixed_predicate();
  check_alternation();
}
