//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>
#include "termface/z3.hh"
#include "tapis/diagramization/aggregation.hh"
#include "tapis/diagramization/array_elimination.hh"
#include "tapis/diagramization/lazy.hh"
#include "tapis/options.hh"
#include "tapis/qdt/learner.hh"

namespace {

  namespace tf = termface::core;
  namespace diagramization = tapis::diagramization;
  namespace ice = tapis::ice;

  void check(bool result, const char *description) {
    if(!result) { throw std::runtime_error(description); }
  }

  tf::Value array(tf::Context &context, bool initial, std::optional<int> exception = std::nullopt) {
    auto term = context.Array.constant(context.Int.sort(), context.Bool.value(initial)->expr());
    if(exception) {
      auto index = context.Int.value(std::to_string(*exception))->expr();
      term = context.store(term, index, context.Bool.value(!initial)->expr());
    }
    auto literal = std::dynamic_pointer_cast<tf::Literal>(context.eval(term));
    check(literal && literal->value()->is_array(), "Failed to evaluate a native test array");
    return literal->value();
  }

  void check_label(const ice::Hypothesis &hypothesis, const ice::Datapoint *point, bool expected) {
    auto predicate = point->predicate();
    const auto &body = hypothesis.at(predicate).body();
    check(predicate->accepts_definition(body), "A bound native index or cell escaped lifting");
    std::vector<tf::Expr> arguments;
    for(const auto &parameter: predicate->parameters()) { arguments.push_back(point->values().at(parameter)->expr()); }
    auto instance = predicate->instantiate(body, predicate->apply(std::move(arguments)));
    termface::Z3Solver solver(body->context());
    solver.set_timeout(2000);
    solver.add(expected ? body->context().Not(instance) : instance);
    check(solver.check() == tf::CheckResult::unsat, "Lifted classifier disagrees with a concrete array");
  }

  void check_replay() {
    tf::Context context;
    auto sort = context.Array.sort(context.Int.sort(), context.Bool.sort());
    tapis::Predicate p(context.UF.constant("P", {sort}, context.Bool.sort()));
    tapis::Problem problem(context, {p, tapis::Predicate(context.Bool.constant("ready"))}, {});
    auto predicate = &problem.predicates().front();
    tapis::QuantifierManager manager(problem, 1);
    tapis::qdt::Learner learner(manager);
    auto &points = learner.datapoint_manager();
    auto off = points.get_concrete_datapoint(predicate, {array(context, false)});
    auto on = points.get_concrete_datapoint(predicate, {array(context, true)});
    auto mixed = points.get_concrete_datapoint(predicate, {array(context, false, 1000)});
    auto ready = points.get_concrete_datapoint(&problem.predicates().back(), {});

    // At width one, every observation of mixed occurs in a positive array.
    // The implication can still be satisfied by choosing ready to be true.
    auto first = learner.synthesize(
            {points.get_implication({}, off), points.get_implication({}, on), points.get_implication({mixed}, ready)});
    check(manager.width() == 1, "Refined before exploring the implication's consequent");
    check_label(std::get<ice::Hypothesis>(first), mixed, true);
    check_label(std::get<ice::Hypothesis>(first), ready, true);

    // Forcing ready false requires rejecting mixed. Two indices can witness
    // unequal cells, so replay must succeed without losing either old fact.
    auto result = learner.synthesize({points.get_implication({ready}, nullptr)});
    for(unsigned round = 0; round < 2; ++round) {
      if(round) { result = learner.synthesize({}); }
      check(manager.width() == 2, "Expected exactly one native width refinement");
      const auto &hypothesis = std::get<ice::Hypothesis>(result);
      check_label(hypothesis, off, true);
      check_label(hypothesis, on, true);
      check_label(hypothesis, mixed, false);
      check_label(hypothesis, ready, false);
    }
  }

  void check_alternation(bool universal) {
    tf::Context context;
    auto sort = context.Array.sort(context.Int.sort(), context.Bool.sort());
    tapis::Predicate p(context.UF.constant("P", {sort}, context.Bool.sort()));
    tapis::Problem problem(context, {p}, {});
    auto predicate = &problem.predicates().front();
    auto plan = tapis::QuantificationPlan::parse(universal ? "forall.exists" : "exists.forall");
    tapis::QuantifierManager manager(problem, 1, plan);
    z3::context z3;
    ice::DatapointManager points(z3);
    ice::DatapointSet sample(z3);
    auto mixed = points.get_concrete_datapoint(predicate, {array(context, false, -1000)});
    check(sample.add_constraint(points.get_implication({}, mixed)), "Inconsistent single fact");

    diagramization::Pipeline pipeline(z3);
    auto lazy = std::make_unique<diagramization::LazyQuantification>(manager, true,
                                                                     std::vector<const tapis::Predicate *>{});
    auto &stage = *lazy;
    pipeline.add(std::move(lazy));
    pipeline.add(std::make_unique<diagramization::ArrayElimination>());
    pipeline.project_views(problem);
    auto outer = manager.block(0)->indices(predicate).front();
    auto inner = manager.block(1)->indices(predicate).front();
    // Every i admits j = i, but no i equals every j. Restricting the
    // diagonal to the one true cell changes which outer tuples can win.
    auto equal = context.eq(outer->quantifier, inner->quantifier);
    auto restricted = universal ? context.And(equal, outer->accessor) : context.Or(context.Not(equal), outer->accessor);
    tapis::attributes::Attribute diagonal(predicate, equal), marked(predicate, restricted);
    tapis::attributes::Attributes tests{{predicate, {&diagonal, &marked}}};
    stage.prepare(sample, tests);
    auto projection = pipeline.reduce(sample.constraints()).front();
    for(auto test: {&diagonal, &marked}) {
      bool expected = test == &diagonal ? universal : !universal;
      z3::solver solver(z3);
      for(auto point: projection->datapoints()) {
        solver.add(point->constant() == z3.bool_val(test->satisfied_by(point)));
      }
      solver.add(projection->formula() != z3.bool_val(expected));
      check(solver.check() == z3::unsat, "Lazy projection lost the dependence on the outer index");
      ice::Hypothesis hypothesis{{predicate, {predicate, test->constraint()}}};
      pipeline.lift(hypothesis);
      check_label(hypothesis, mixed, expected);
    }
  }

  void check_mixed_sorts() {
    tf::Context context;
    auto sized = context.SizedArray.sort(context.Bool.sort());
    auto native = context.Array.sort(context.Int.sort(), context.Bool.sort());
    tapis::Predicate p(context.UF.constant("P", {sized, native}, context.Bool.sort()), {{"finite"}, {"total"}});
    tapis::Problem problem(context, {p}, {});
    auto predicate = &problem.predicates().front();
    tapis::QuantifierManager manager(problem, 1, tapis::QuantificationPlan::parse("exists[total]"));
    tapis::qdt::Learner learner(manager);
    auto &points = learner.datapoint_manager();
    auto empty = context.SizedArray.value(context.Bool.sort(), {});
    auto no = points.get_concrete_datapoint(predicate, {empty, array(context, false)});
    auto yes = points.get_concrete_datapoint(predicate, {empty, array(context, false, -1000)});
    auto result = learner.synthesize({points.get_implication({}, yes), points.get_implication({no}, nullptr)});
    check(manager.width() == 1, "A single negative index should suffice");
    check_label(std::get<ice::Hypothesis>(result), yes, true);
    check_label(std::get<ice::Hypothesis>(result), no, false);
  }

  void check_endpoint_scope(bool outer) {
    tf::Context context;
    auto integer = context.Int.sort();
    auto sort = context.Array.sort(integer, integer);
    tapis::Predicate p(context.UF.constant("P", {sort}, context.Bool.sort()), {{"a"}});
    tapis::Problem problem(context, {p}, {});
    auto predicate = &problem.predicates().front();
    auto array = predicate->parameters().front();
    auto plan = tapis::aggregation::Plan::parse("sum[a],count[a]");
    plan.validate(problem);
    tapis::QuantifierManager manager(problem, 1);
    z3::context z3;
    ice::DatapointManager points(z3);
    ice::DatapointSet sample(z3);
    auto one = context.Int.value("1")->expr();
    auto uniform = std::dynamic_pointer_cast<tf::Literal>(context.eval(context.Array.constant(integer, one)));
    auto point = points.get_concrete_datapoint(predicate, {uniform->value()});
    check(sample.add_constraint(points.get_implication({}, point)), "Inconsistent aggregate sample");

    diagramization::Pipeline pipeline(z3);
    auto lazy = std::make_unique<diagramization::LazyQuantification>(manager, true,
                                                                     std::vector<const tapis::Predicate *>{});
    auto &stage = *lazy;
    stage.enable_endpoints(plan, 1, outer);
    pipeline.add(std::move(lazy));
    pipeline.add(std::make_unique<diagramization::Aggregation>(problem, plan));
    pipeline.add(std::make_unique<diagramization::ArrayElimination>());
    auto direct = pipeline.project_views(problem);
    check(direct.at(predicate).endpoints.empty(), "Expected direct native observations first");
    check(stage.refine(sample), "Could not activate symbolic endpoints");
    auto views = pipeline.project_views(problem);
    const auto &view = views.at(predicate);
    auto q = view.endpoints.at(array).front();
    auto k = manager.quantifiers(predicate).front();
    tf::Expr sum, count;
    for(const auto &column: view.dimensions) {
      auto term = tapis::aggregation::Term::match(column);
      if(!term || term->upper() != q || !term->lower()->is_literal()) { continue; }
      if(!term->counted_value()) { sum = column; }
      if(term->counted_value() == k->accessor) { count = column; }
    }
    check(sum && count, "Missing aggregate observations at the native endpoint");
    // On the constant-one array the two prefixes agree for every q.
    // An inner q can always equal k+1, an outer one cannot.
    auto shift = context.eq(q, context.add(k->quantifier, one));
    auto matrix = context.And(shift, context.eq(sum, count));
    tapis::attributes::Attribute test(predicate, matrix);
    pipeline.prepare(sample, {{predicate, {&test}}});
    auto projected = pipeline.reduce(sample.constraints()).front();
    z3::solver solver(z3);
    for(auto leaf: projected->datapoints()) { solver.add(leaf->constant() == z3.bool_val(test.satisfied_by(leaf))); }
    solver.add(outer ? projected->formula() : !projected->formula());
    check(solver.check() == z3::unsat, "Native endpoint scope changed the learned property");
    ice::Hypothesis solution{{predicate, {predicate, matrix}}};
    pipeline.lift(solution);
    const auto &body = solution.at(predicate).body();
    check(predicate->accepts_definition(body), "A native endpoint or counted value escaped lifting");
    auto text = context.to_string(body);
    check((text.find("!q!") != std::string::npos) == outer, "Incorrect elimination of q = k + 1");
  }

  void check_endpoint_replay() {
    auto &options = tapis::get_options().ice.qdt;
    auto saved = options;
    options.aggregation = tapis::aggregation::Plan::parse("sum");
    options.aggregators = 1;
    tf::Context context;
    auto sort = context.Array.sort(context.Int.sort(), context.Int.sort());
    tapis::Predicate p(context.UF.constant("P", {sort}, context.Bool.sort()));
    tapis::Problem problem(context, {p}, {});
    auto predicate = &problem.predicates().front();
    tapis::QuantifierManager manager(problem, 1, tapis::QuantificationPlan::parse("none"));
    tapis::qdt::Learner learner(manager);
    auto &points = learner.datapoint_manager();
    auto point = [&](int value) {
      auto constant = context.Array.constant(context.Int.sort(), context.Int.value(std::to_string(value))->expr());
      auto literal = std::dynamic_pointer_cast<tf::Literal>(context.eval(constant));
      return points.get_concrete_datapoint(predicate, {literal->value()});
    };
    auto zeros = point(0), ones = point(1);
    // No scalar argument can bound a prefix. A symbolic endpoint is essential.
    auto first = learner.synthesize({points.get_implication({zeros}, nullptr)});
    check(std::holds_alternative<ice::Hypothesis>(first), "Failed to learn a negative native sample");
    auto result = learner.synthesize({points.get_implication({}, ones)});
    options = saved;
    check(std::holds_alternative<ice::Hypothesis>(result), "Failed to refine native aggregate observations");
    const auto &body = std::get<ice::Hypothesis>(result).at(predicate).body();
    check(predicate->accepts_definition(body), "The native aggregate symbol escaped the solution vocabulary");
    check(context.to_string(body).find("(sum ") != std::string::npos, "Missing native sum after replay");
  }

} // namespace

int main() {
  check_replay();
  check_alternation(true);
  check_alternation(false);
  check_mixed_sorts();
  check_endpoint_scope(false);
  check_endpoint_scope(true);
  check_endpoint_replay();
}
