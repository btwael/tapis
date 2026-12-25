//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include <initializer_list>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>
#include "termface/solvers/z3/solver.hh"
#include "tapis/attributes/attribute.hh"
#include "tapis/diagramization/aggregation.hh"
#include "tapis/diagramization/array_elimination.hh"
#include "tapis/diagramization/composition.hh"
#include "tapis/diagramization/endpoints.hh"
#include "tapis/diagramization/equality.hh"
#include "tapis/diagramization/existential.hh"
#include "tapis/diagramization/pipeline.hh"
#include "tapis/diagramization/universal.hh"
#include "tapis/options.hh"
#include "tapis/qdt/learner.hh"

namespace {

  namespace tf = termface::core;
  namespace diagramization = tapis::diagramization;
  namespace ice = tapis::ice;

  void check(bool result, const char *description) {
    if(!result) { throw std::runtime_error(description); }
  }

  //*-- Arrays
  struct Arrays {
    tf::Context context;
    tf::Sort array = context.SizedArray.sort(context.Int.sort());
    tapis::Predicate p{context.UF.constant("P", {array}, context.Bool.sort())};
    tapis::Problem problem{context, {p, tapis::Predicate(context.Bool.constant("ready"))}, {}};
    const tapis::Predicate *predicate = &problem.predicates().front();

    //*- methods

    const ice::Datapoint *point(ice::DatapointManager &points, std::initializer_list<int> cells) {
      std::vector<tf::Value> elements;
      for(auto cell: cells) { elements.push_back(context.Int.value(std::to_string(cell))); }
      return points.get_concrete_datapoint(predicate, {context.SizedArray.value(context.Int.sort(), elements)});
    }

    void check_label(const tf::Expr &body, const ice::Datapoint *point, bool expected) {
      check(predicate->accepts_definition(body), "A bound index or accessor escaped the projection");
      auto argument = point->values().at(predicate->parameters().front())->expr();
      auto instance = predicate->instantiate(body, predicate->apply({argument}));
      termface::solvers::z3::Solver solver(context);
      solver.add(expected ? context.Not(instance) : instance);
      check(solver.check() == tf::CheckResult::unsat, "Lifted classifier disagrees with the concrete label");
    }
  };

  void check_projection(tf::Quantifier mode) {
    Arrays a;
    z3::context context;
    ice::DatapointManager points(context);
    tapis::QuantifierManager manager(a.problem, 2);
    diagramization::Pipeline pipeline(context);
    bool existential = mode == tf::Quantifier::exists;
    if(existential) {
      pipeline.add(std::make_unique<diagramization::Existential>(manager, true));
    } else {
      pipeline.add(std::make_unique<diagramization::Universal>(manager, true));
    }
    pipeline.add(std::make_unique<diagramization::ArrayElimination>());
    auto project = [&](const ice::Datapoint *point) {
      return pipeline.reduce(ice::DatapointConstraints{points.get_implication({}, point)}).front();
    };
    auto lift = [&](const tf::Expr &body) {
      ice::Hypothesis hypothesis{{a.predicate, {a.predicate, body}}};
      pipeline.lift(hypothesis);
      return hypothesis.at(a.predicate).body();
    };

    // An empty domain fixes the label, even for a classifier independent of the indices.
    auto empty = a.point(points, {});
    auto projected = project(empty);
    auto label = projected->formula().simplify();
    check(projected->datapoints().empty() && (existential ? label.is_false() : label.is_true()),
          "Wrong classification of an empty index domain");
    a.check_label(lift(a.context.Bool.value(existential)->expr()), empty, !existential);
    auto impossible = existential ? points.get_implication({}, empty) : points.get_implication({empty}, nullptr);
    ice::DatapointSet concrete(context), reduced(context);
    check(concrete.add_constraint(impossible) &&
                  !reduced.add_constraints(pipeline.reduce(ice::DatapointConstraints{impossible})),
          "Confused an impossible projection with a concrete contradiction");
    check(!pipeline.refine(concrete), "Adding indices cannot change the label of an empty projection");

    auto singleton = a.point(points, {1});
    auto pair = a.point(points, {1, 0});
    check(project(singleton)->datapoints().size() == 1, "Excluded equal indices");
    auto two = project(pair);
    const auto &leaves = two->datapoints();
    check(leaves.size() == 3, "Expected the three ordered index pairs (0,0), (0,1), (1,1)");
    z3::expr_vector labels(context);
    for(auto leaf: leaves) { labels.push_back(leaf->constant()); }
    z3::solver solver(context);
    solver.add(two->formula() != (existential ? z3::mk_or(labels) : z3::mk_and(labels)));
    check(solver.check() == z3::unsat, "Incorrect Boolean combination of projected labels");

    const auto &indices = manager.quantifiers(a.predicate);
    auto ordered = a.context.le(indices[0]->quantifier, indices[1]->quantifier);
    a.check_label(lift(existential ? a.context.Not(ordered) : ordered), pair, !existential);
    auto first = a.context.eq(indices[0]->accessor, a.context.Int.value("1")->expr());
    a.check_label(lift(first), pair, existential);
    a.check_label(lift(first), singleton, true);
  }

  void check_implication() {
    Arrays a;
    z3::context context;
    ice::DatapointManager points(context);
    tapis::QuantifierManager manager(a.problem, 1);
    diagramization::Pipeline pipeline(context);
    pipeline.add(std::make_unique<diagramization::Existential>(manager, true));
    pipeline.add(std::make_unique<diagramization::ArrayElimination>());
    auto x = a.point(points, {1, 2}), y = a.point(points, {3, 4}), z = a.point(points, {5, 6});
    auto formula = [&](const ice::Datapoint *point) {
      const auto &leaves =
              pipeline.reduce(ice::DatapointConstraints{points.get_implication({}, point)}).front()->datapoints();
      return leaves.at(0)->constant() || leaves.at(1)->constant();
    };
    auto expected = z3::implies(formula(x) && formula(y), formula(z));
    auto implication = points.get_implication({x, y}, z);
    auto actual = pipeline.reduce(ice::DatapointConstraints{implication}).front();
    z3::solver solver(context);
    solver.add(actual->formula() != expected);
    check(actual->datapoints().size() == 6 && solver.check() == z3::unsat,
          "Failed to preserve the grouping of a nonlinear implication");
  }

  void check_refinement() {
    Arrays a;
    tapis::QuantifierManager manager(a.problem, 1, tapis::QuantificationPlan::parse("exists"));
    tapis::qdt::Learner learner(manager);
    auto &points = learner.datapoint_manager();
    auto left = a.point(points, {1, 0}), right = a.point(points, {0, 1}), both = a.point(points, {1, 1});
    auto negatives =
            learner.synthesize({points.get_implication({left}, nullptr), points.get_implication({right}, nullptr)});
    check(std::holds_alternative<ice::Hypothesis>(negatives) && manager.quantifiers(a.predicate).size() == 1,
          "Refined a consistent existential sample");

    // Each individual witness in [1,1] also occurs in a negative example.
    // A pair of distinct witnesses can separate it after replaying both negatives.
    auto result = learner.synthesize({points.get_implication({}, both)});
    check(std::holds_alternative<ice::Hypothesis>(result) && manager.quantifiers(a.predicate).size() == 2,
          "Failed to refine from one to two existential indices");
    const auto &body = std::get<ice::Hypothesis>(result).at(a.predicate).body();
    a.check_label(body, left, false);
    a.check_label(body, right, false);
    a.check_label(body, both, true);
    auto conflict = learner.synthesize({points.get_implication({both}, nullptr)});
    check(std::get<ice::LearningFailure>(conflict) == ice::LearningFailure::inconsistent,
          "Did not detect a contradiction in the concrete sample");
  }

  void check_composition() {
    tf::Context context;
    auto integer = context.Int.sort();
    auto array = context.SizedArray.sort(integer);
    tapis::Predicate p(context.UF.constant("P", {array, integer}, context.Bool.sort()));
    tapis::Problem problem(context, {p}, {});
    auto source = &problem.predicates().front();
    auto n = source->parameters()[1];
    auto length = source->length(0);
    tapis::Solution invariants{{source->symbol(), context.eq(n, length)}};

    z3::context z3;
    diagramization::Pipeline pipeline(z3);
    auto outer = std::make_unique<diagramization::Conjoin>();
    const auto &[left, right] = outer->split(source);
    auto inner = std::make_unique<diagramization::Disjoin>();
    const auto &[first, second] = inner->split(&right);
    pipeline.add(std::move(outer));
    pipeline.add(std::move(inner));
    pipeline.add(std::make_unique<diagramization::ArrayElimination>());
    pipeline.add(std::make_unique<diagramization::Equality>(problem, invariants));
    auto views = pipeline.project_views(problem);
    check(views.size() == 3 && !views.contains(source), "Did not replace the source predicate");
    for(auto target: {&left, &first, &second}) {
      const auto &view = views.at(target);
      check(view.source == source && view.aliases.at(length) == n && view.dimensions == std::vector<tf::Expr>{n},
            "Composition lost source terms or aliases");
    }

    ice::DatapointManager points(z3);
    auto one = context.Int.value("1");
    auto a = context.SizedArray.value(integer, {one});
    auto example = points.get_concrete_datapoint(source, {a, one});
    auto reduced = pipeline.reduce({points.get_implication({}, example)}).front();
    const auto &leaves = reduced->datapoints();
    check(leaves.size() == 3 && leaves[0]->predicate() == &left && leaves[1]->predicate() == &first &&
                  leaves[2]->predicate() == &second && leaves[2]->values().size() == 1,
          "Merged distinct targets with the same tuple");
    auto expected = leaves[0]->constant() && (leaves[1]->constant() || leaves[2]->constant());
    z3::solver solver(z3);
    solver.add(reduced->formula() != expected);
    check(solver.check() == z3::unsat, "Lost grouping during projection");

    auto yes = context.Bool.True(), no = context.Bool.False();
    ice::Hypothesis solution{{&left, {&left, no}}, {&first, {&first, no}}, {&second, {&second, yes}}};
    pipeline.lift(solution);
    check(solution.size() == 1 && solution.at(source).body()->sy_equals(context.And(no, context.Or(no, yes))),
          "Did not lift the complete solution in reverse pass order");

    auto other = points.get_concrete_datapoint(source, {a, context.Int.value("2")});
    check(pipeline.observe({points.get_implication({other}, nullptr)}), "Failed to drop a stale source equality");
    pipeline.clear();
    auto restored = pipeline.project_views(problem);
    for(auto target: {&left, &first, &second}) {
      check(restored.at(target).aliases.empty(), "Retained an invalid alias in a composition branch");
    }
  }

  void check_mixed(const std::string &mode) {
    Arrays a;
    // Start without indices so the first projection must already replay both branches.
    tapis::QuantifierManager manager(a.problem, 0, tapis::QuantificationPlan::parse(mode));
    tapis::qdt::Learner learner(manager);
    auto &points = learner.datapoint_manager();
    auto ready = points.get_concrete_datapoint(&a.problem.predicates().back(), {});
    ice::Datapoints positives{a.point(points, {1, 0}), a.point(points, {0, 1})};
    ice::Datapoints negatives{a.point(points, {0, 0}), a.point(points, {1, 2})};
    auto both = a.point(points, {1, 1}), empty = a.point(points, {});

    // At one index neither quantifier alone can separate the two pairs.
    // The conjunction requires every cell to be <= 1 and some cell to be 1.
    // Its negation gives the dual disjunction on the same observations.
    bool conjunction = mode == "forall&exists";
    if(!conjunction) { positives.swap(negatives); }
    auto check_result = [&](const ice::LearningResult &result, std::size_t indices) {
      auto hypothesis = std::get_if<ice::Hypothesis>(&result);
      check(hypothesis && hypothesis->size() == 2 && manager.quantifiers(a.predicate).size() == indices,
            "Expected one lifted definition per source predicate and synchronized indices");
      check(hypothesis->at(ready->predicate()).body()->sy_equals(a.context.Bool.True()), "Lost the nullary fact");
      const auto &body = hypothesis->at(a.predicate).body();
      for(auto point: positives) { a.check_label(body, point, true); }
      for(auto point: negatives) { a.check_label(body, point, false); }
      a.check_label(body, empty, !conjunction);
      if(indices == 2) { a.check_label(body, both, !conjunction); }
    };

    auto first = learner.synthesize({points.get_implication({}, ready), points.get_implication({}, positives[0]),
                                     points.get_implication({ready, positives[0]}, positives[1]),
                                     points.get_implication({negatives[0]}, nullptr),
                                     points.get_implication({negatives[1]}, nullptr)});
    check_result(first, 1);

    // Adding [1,1] forces the learner to distinguish equal and unequal pairs.
    auto extra = conjunction ? points.get_implication({both}, nullptr) : points.get_implication({}, both);
    check_result(learner.synthesize({extra}), 2);

    auto impossible = conjunction ? points.get_implication({}, empty) : points.get_implication({empty}, nullptr);
    auto result = learner.synthesize({impossible});
    check(std::get<ice::LearningFailure>(result) == ice::LearningFailure::insufficient &&
                  manager.quantifiers(a.predicate).size() == 2,
          "Tried to refine a fixed empty-domain classification");
  }

  void check_nested(const std::string &mode) {
    Arrays a;
    z3::context context;
    ice::DatapointManager points(context);
    auto plan = tapis::QuantificationPlan::parse(mode);
    tapis::QuantifierManager manager(a.problem, 1, plan);
    diagramization::Pipeline pipeline(context);
    for(std::size_t depth = 0; depth < manager.depth(); ++depth) {
      pipeline.add(std::make_unique<diagramization::Quantification>(manager, depth));
    }
    pipeline.add(std::make_unique<diagramization::ArrayElimination>());
    pipeline.project_views(a.problem);
    auto pair = a.point(points, {7, 7});
    auto example = points.get_implication({}, pair);
    auto projection = pipeline.reduce({example}).front();
    const auto &leaves = projection->datapoints();
    check(leaves.size() == 4, "Expected the full product including (1,0) across blocks");
    auto label = [&](std::size_t index) { return leaves[index]->constant(); };
    bool forall_first = mode == "forall.exists";
    auto expected = forall_first ? (label(0) || label(1)) && (label(2) || label(3))
                                 : (label(0) && label(1)) || (label(2) && label(3));
    z3::solver solver(context);
    solver.add(projection->formula() != expected);
    check(solver.check() == z3::unsat, "Nested projection lost the outer assignment");

    // Every position in [7,7] has a distinct equal companion. No one
    // position can be distinct from all positions, including itself.
    auto outer = manager.block(0)->indices(a.predicate).front();
    auto inner = manager.block(1)->indices(a.predicate).front();
    auto different = a.context.Not(a.context.eq(outer->quantifier, inner->quantifier));
    auto matrix = a.context.And(different, a.context.eq(outer->accessor, inner->accessor));
    ice::Hypothesis hypothesis{{a.predicate, {a.predicate, matrix}}};
    pipeline.lift(hypothesis);
    auto &definition = hypothesis.at(a.predicate);
    check(a.predicate->accepts_definition(definition.body()), "An outer index escaped a nested definition");
    auto body = definition.bounded_body(2);
    a.check_label(body, pair, forall_first);
    a.check_label(body, a.point(points, {}), forall_first);
    a.check_label(body, a.point(points, {7}), false);
    a.check_label(body, a.point(points, {7, 8}), false);

    manager.increase(1);
    pipeline.clear();
    pipeline.project_views(a.problem);
    check(pipeline.reduce({example}).front()->datapoints().size() == 9,
          "Each block should independently enumerate three ordered pairs");

    tapis::QuantifierManager initial(a.problem, 0, plan);
    tapis::qdt::Learner learner(initial);
    auto &sample = learner.datapoint_manager();
    auto yes = a.point(sample, {1, 1}), no = a.point(sample, {0, 0});
    auto result = learner.synthesize({sample.get_implication({}, yes), sample.get_implication({no}, nullptr)});
    check(std::holds_alternative<ice::Hypothesis>(result) && initial.width() == 1 &&
                  initial.quantifiers(a.predicate).size() == 2,
          "Expected a single refinement and replay for the entire prefix");
  }

  void check_selected_arrays() {
    tf::Context context;
    auto integer = context.Int.sort();
    auto array = context.SizedArray.sort(integer);
    tapis::Predicate p(context.UF.constant("P", {array, array}, context.Bool.sort()), {{"a"}, {"b"}});
    tapis::Problem problem(context, {p}, {});
    auto source = &problem.predicates().front();
    auto empty = context.SizedArray.value(integer, {});
    auto one = context.SizedArray.value(integer, {context.Int.value("1")});
    auto two = context.SizedArray.value(integer, {context.Int.value("2")});
    tapis::QuantifierManager manager(problem, 1, tapis::QuantificationPlan::parse("forall[a].exists[b]"));
    z3::context z3;
    ice::DatapointManager points(z3);
    diagramization::Pipeline pipeline(z3);
    pipeline.add(std::make_unique<diagramization::Quantification>(manager, 0));
    pipeline.add(std::make_unique<diagramization::Quantification>(manager, 1));
    auto body = manager.quantify(source, context.Bool.True());
    for(auto first: {empty, one}) {
      auto point = points.get_concrete_datapoint(source, {first, empty});
      auto projection = pipeline.reduce({points.get_implication({}, point)}).front();
      auto label = projection->formula().simplify();
      check(projection->datapoints().empty() && (first == empty ? label.is_true() : label.is_false()),
            "An empty inner domain must be evaluated inside the outer block");
      auto instance = source->instantiate(body, source->apply({first->expr(), empty->expr()}));
      termface::solvers::z3::Solver solver(context);
      solver.add(first == empty ? context.Not(instance) : instance);
      check(solver.check() == tf::CheckResult::unsat, "Lost empty-domain guards for a constant matrix");
    }

    // Observing a repeatedly cannot distinguish two states differing only in b.
    tapis::QuantifierManager selected(problem, 1, tapis::QuantificationPlan::parse("forall[a].exists[a]"));
    tapis::qdt::Learner learner(selected);
    auto &sample = learner.datapoint_manager();
    auto yes = sample.get_concrete_datapoint(source, {one, one});
    auto no = sample.get_concrete_datapoint(source, {one, two});
    auto result = learner.synthesize({sample.get_implication({}, yes), sample.get_implication({no}, nullptr)});
    check(std::get<ice::LearningFailure>(result) == ice::LearningFailure::insufficient && selected.width() == 1,
          "An omitted array should cause neither unbounded refinement nor concrete unsafety");
  }

  tf::Expr find_dimension(const tapis::LearningView &view, const tf::Expr &term) {
    for(const auto &column: view.dimensions) {
      if(column->sy_equals(term)) { return column; }
    }
    throw std::runtime_error("Missing aggregate dimension");
  }

  void check_aggregation() {
    tf::Context context;
    auto integer = context.Int.sort();
    auto array = context.SizedArray.sort(integer);
    tapis::Predicate p(context.UF.constant("P", {array, integer, integer, integer}, context.Bool.sort()),
                       {{"a"}, {"lo"}, {"hi"}, {"v"}});
    auto zero = context.Int.value("0");
    auto one = context.Int.value("1");
    auto arguments = p.parameters();
    auto atom = p.apply(arguments);
    auto index = context.sub(arguments[2], one->expr());
    auto guard = context.eq(context.SizedArray.select(arguments[0], index, zero->expr()), arguments[3]);
    tapis::Problem problem(context, {p}, {tapis::Assertion(tapis::CHCClause{arguments, guard, {atom}, atom})});
    problem.set_parameter_buckets(
            p.symbol(), {tapis::ordinary_bucket, tapis::index_bucket, tapis::index_bucket, tapis::data_bucket});
    auto source = &problem.predicates().front();
    const auto &args = source->parameters();
    auto cells = context.SizedArray.value(integer, {context.Int.value("9223372036854775807"), one, zero});
    auto empty = context.SizedArray.value(integer, {});
    z3::context z3;
    ice::DatapointManager points(z3);
    diagramization::Pipeline pipeline(z3);
    auto plan = tapis::aggregation::Plan::parse("sum[a],count[a]");
    pipeline.add(std::make_unique<diagramization::Aggregation>(problem, plan));
    pipeline.add(std::make_unique<diagramization::ArrayElimination>());
    auto views = pipeline.project_views(problem);
    auto project = [&](const tf::Value &input, const char *lower, const char *upper) {
      auto point =
              points.get_concrete_datapoint(source, {input, context.Int.value(lower), context.Int.value(upper), zero});
      return pipeline.reduce({points.get_implication({}, point)}).front()->datapoints().at(0);
    };
    auto value = [&](const ice::Datapoint *point, const tf::Expr &term) {
      return tapis::attributes::evaluate_term(find_dimension(views.at(source), term), point)->to_string();
    };
    auto sum = context.SizedArray.sum(args[0], zero->expr(), args[2]);
    auto count = context.SizedArray.count(args[0], zero->expr(), args[2], args[3]);
    for(const auto &column: views.at(source).dimensions) {
      if(auto term = tapis::aggregation::Term::match(column)) {
        check(term->lower() != args[1] && term->upper() != args[1] &&
                      (!term->counted_value() || term->counted_value() == args[3]),
              "Use the actual subscript and guard before trying unrelated bounds and count targets");
      }
    }
    auto clipped = project(cells, "-2", "7");
    check(value(clipped, sum) == "9223372036854775808" && value(clipped, count) == "1",
          "Clipped aggregates must be exact and ignore out-of-bounds cells");
    auto no_cells = project(empty, "-2", "7");
    check(value(no_cells, sum) == "0" && value(no_cells, count) == "0", "An empty array has zero aggregates");

    ice::DatapointSet sample(z3);
    check(pipeline.refine(sample), "Expected range refinement for two independent bounds");
    pipeline.clear();
    views = pipeline.project_views(problem);
    auto range = context.SizedArray.sum(args[0], args[1], args[2]);
    auto suffix = context.SizedArray.count(args[0], args[1], source->length(0), zero->expr());
    check(value(project(cells, "-2", "7"), suffix) == "1", "Missing count targets after refinement");
    check(value(project(cells, "1", "2"), range) == "1" && value(project(cells, "2", "1"), range) == "0",
          "Ranges must be half-open and empty when reversed");
    check(!pipeline.refine(sample), "Repeated range refinement");
  }

  void check_quantified_aggregation() {
    tf::Context context;
    auto integer = context.Int.sort();
    auto array = context.SizedArray.sort(integer);
    tapis::Predicate p(context.UF.constant("P", {array, array}, context.Bool.sort()), {{"a"}, {"b"}});
    tapis::Problem problem(context, {p}, {});
    auto source = &problem.predicates().front();
    auto zero = context.Int.value("0");
    auto two = context.Int.value("2");
    auto a = context.SizedArray.value(integer, {two, two, zero});
    auto b = context.SizedArray.value(integer, {zero, two});
    tapis::QuantifierManager manager(problem, 1, tapis::QuantificationPlan::parse("forall[b]"));
    z3::context z3;
    ice::DatapointManager points(z3);
    diagramization::Pipeline pipeline(z3);
    pipeline.add(std::make_unique<diagramization::Quantification>(manager, 0));
    auto plan = tapis::aggregation::Plan::parse("sum[a],count[a]");
    pipeline.add(std::make_unique<diagramization::Aggregation>(problem, plan));
    pipeline.add(std::make_unique<diagramization::ArrayElimination>());
    auto views = pipeline.project_views(problem);
    const auto &view = views.at(source);
    auto index = manager.quantifiers(source).front();
    auto first = source->parameters()[0];
    auto sum = find_dimension(view, context.SizedArray.sum(first, zero->expr(), index->quantifier));
    auto count =
            find_dimension(view, context.SizedArray.count(first, zero->expr(), source->length(0), index->accessor));
    for(const auto &column: view.dimensions) {
      if(auto term = tapis::aggregation::Term::match(column)) {
        check(term->array() == first, "An ignored array acquired aggregate dimensions");
      }
    }
    auto point = points.get_concrete_datapoint(source, {a, b});
    auto projection = pipeline.reduce({points.get_implication({}, point)}).front();
    const auto &leaves = projection->datapoints();
    auto test = context.eq(sum, count);
    tapis::attributes::Attribute attribute(source, test);
    check(leaves.size() == 2 && !attribute.satisfied_by(leaves[0]) && attribute.satisfied_by(leaves[1]),
          "An aggregate must use the current index and counted cell of the other array");
    ice::Hypothesis solution{{source, {source, test}}};
    pipeline.lift(solution);
    check(source->accepts_definition(solution.at(source).body()), "A bound or counted cell escaped aggregate lifting");
  }

  void check_endpoints() {
    tf::Context context;
    auto integer = context.Int.sort();
    auto array = context.SizedArray.sort(integer);
    tapis::Predicate p(context.UF.constant("P", {array, array}, context.Bool.sort()), {{"a"}, {"b"}});
    tapis::Problem problem(context, {p}, {});
    auto source = &problem.predicates().front();
    auto a = source->parameters()[0];
    auto zero = context.Int.value("0"), one = context.Int.value("1");
    auto cells = context.SizedArray.value(integer, {one, zero, one});
    z3::context z3;
    ice::DatapointManager points(z3);
    diagramization::Pipeline pipeline(z3);
    auto plan = tapis::aggregation::Plan::parse("sum[a],count[a]");
    pipeline.add(std::make_unique<diagramization::Endpoints>(plan, 1));
    pipeline.add(std::make_unique<diagramization::Aggregation>(problem, plan));
    pipeline.add(std::make_unique<diagramization::ArrayElimination>());
    auto views = pipeline.project_views(problem);
    const auto &cuts = views.at(source).endpoints;
    check(cuts.size() == 1 && cuts.at(a).size() == 1, "Sum and count must share one cut on the selected array");
    auto q = cuts.at(a).front();
    auto sum = find_dimension(views.at(source), context.SizedArray.sum(a, zero->expr(), q));
    auto count = find_dimension(views.at(source), context.SizedArray.count(a, zero->expr(), q, zero->expr()));
    auto fact = [&](const tf::Value &value) {
      return points.get_implication({}, points.get_concrete_datapoint(source, {value, cells}));
    };
    auto empty = pipeline.reduce({fact(context.SizedArray.value(integer, {}))}).front();
    auto value = [](const ice::Datapoint *point, const tf::Expr &term) {
      return point->values().at(term)->to_string();
    };
    check(empty->datapoints().size() == 1 && value(empty->datapoints()[0], q) == "0" &&
                  value(empty->datapoints()[0], sum) == "0" && value(empty->datapoints()[0], count) == "0",
          "An empty array has exactly one endpoint");
    auto positive = fact(cells);
    auto projection = pipeline.reduce({positive}).front();
    const auto &leaves = projection->datapoints();
    check(leaves.size() == 4 && value(leaves[1], sum) == "1" && value(leaves[1], count) == "0" &&
                  value(leaves[3], q) == "3" && value(leaves[3], sum) == "2" && value(leaves[3], count) == "1",
          "Missing or incorrect inclusive endpoint");

    // At every single cut [1,0,1] agrees with one of the negatives.
    // Cuts 1 and 2 together distinguish it from both.
    auto negative = [&](std::vector<tf::Value> elements) {
      auto input = context.SizedArray.value(integer, std::move(elements));
      return points.get_implication({points.get_concrete_datapoint(source, {input, cells})}, nullptr);
    };
    ice::DatapointSet concrete(z3), reduced(z3);
    check(concrete.add_constraints({negative({one, one, zero}), negative({zero, one, one}), positive}) &&
                  !reduced.add_constraints(pipeline.reduce(concrete.constraints())),
          "Expected a conflict only in the one-cut projection");
    check(pipeline.refine(concrete), "Failed to refine the endpoint width");
    reduced.clear();
    pipeline.clear();
    views = pipeline.project_views(problem);
    const auto &pair = views.at(source).endpoints.at(a);
    check(pair.size() == 2 && reduced.add_constraints(pipeline.reduce(concrete.constraints())),
          "Two cuts should resolve the projected conflict on replay");
    auto range = find_dimension(views.at(source), context.SizedArray.sum(a, pair[0], pair[1]));
    auto hits = find_dimension(views.at(source), context.SizedArray.count(a, pair[0], pair[1], zero->expr()));
    const auto &tuples = pipeline.reduce({positive}).front()->datapoints();
    check(tuples.size() == 16 && value(tuples[7], range) == "1" && value(tuples[7], hits) == "1" &&
                  value(tuples[13], range) == "0" && value(tuples[13], hits) == "0",
          "Expected the full endpoint product including [1,3) and [3,1)");
  }

  void check_endpoint_order(bool outer) {
    Arrays a;
    z3::context z3;
    ice::DatapointManager points(z3);
    tapis::QuantifierManager manager(a.problem, 1);
    diagramization::Pipeline pipeline(z3);
    auto plan = tapis::aggregation::Plan::parse("count");
    auto endpoints = std::make_unique<diagramization::Endpoints>(plan, 1);
    if(outer) { pipeline.add(std::move(endpoints)); }
    pipeline.add(std::make_unique<diagramization::Quantification>(manager, 0));
    if(!outer) { pipeline.add(std::move(endpoints)); }
    pipeline.add(std::make_unique<diagramization::Aggregation>(a.problem, plan));
    pipeline.add(std::make_unique<diagramization::ArrayElimination>());
    auto views = pipeline.project_views(a.problem);
    const auto &view = views.at(a.predicate);
    auto array = a.predicate->parameters()[0];
    auto q = view.endpoints.at(array).front();
    auto k = manager.quantifiers(a.predicate).front();
    auto zero = a.context.Int.value("0")->expr(), one = a.context.Int.value("1")->expr();
    auto count = find_dimension(view, a.context.SizedArray.count(array, zero, q, k->accessor));
    // q = k + 1 can be eliminated inside forall, but one outer q cannot
    // depend on k. The counted cell must remain bound in either order.
    auto next = a.context.eq(q, a.context.add(k->quantifier, one));
    auto matrix = a.context.And(next, a.context.lt(zero, count));
    auto pair = a.point(points, {3, 5});
    auto projected = pipeline.reduce({points.get_implication({}, pair)}).front();
    tapis::attributes::Attribute test(a.predicate, matrix);
    z3::solver solver(z3);
    for(auto leaf: projected->datapoints()) { solver.add(leaf->constant() == z3.bool_val(test.satisfied_by(leaf))); }
    solver.add(outer ? projected->formula() : !projected->formula());
    check(projected->datapoints().size() == 6 && solver.check() == z3::unsat, "Incorrect nesting of endpoint labels");
    ice::Hypothesis solution{{a.predicate, {a.predicate, matrix}}};
    pipeline.lift(solution);
    const auto &definition = solution.at(a.predicate);
    check(a.predicate->accepts_definition(definition.body()), "An endpoint or counted cell escaped its scope");
    auto body = definition.bounded_body(2);
    a.check_label(body, pair, !outer);
    a.check_label(body, a.point(points, {3}), true);
    a.check_label(body, a.point(points, {}), true);
  }

  void check_endpoint_replay() {
    Arrays a;
    auto &options = tapis::get_options().ice.qdt;
    auto saved = options;
    options.aggregation = tapis::aggregation::Plan::parse("sum,count");
    options.aggregators = 1;
    tapis::QuantifierManager manager(a.problem, 1, tapis::QuantificationPlan::parse("none"));
    tapis::qdt::Learner learner(manager);
    auto &points = learner.datapoint_manager();
    auto left = a.point(points, {1, 1, 0}), right = a.point(points, {0, 1, 1}), both = a.point(points, {1, 0, 1});
    auto first =
            learner.synthesize({points.get_implication({left}, nullptr), points.get_implication({right}, nullptr)});
    check(std::holds_alternative<ice::Hypothesis>(first), "Failed to learn the negative samples");
    auto result = learner.synthesize({points.get_implication({}, both)});
    options = saved;
    check(std::holds_alternative<ice::Hypothesis>(result), "Failed to refine endpoints automatically");
    auto body = std::get<ice::Hypothesis>(result).at(a.predicate).bounded_body(3);
    a.check_label(body, left, false);
    a.check_label(body, right, false);
    a.check_label(body, both, true);
  }

  void check_zero_indices() {
    Arrays a;
    z3::context context;
    ice::DatapointManager points(context);
    tapis::QuantifierManager manager(a.problem, 0);
    diagramization::Pipeline pipeline(context);
    pipeline.add(std::make_unique<diagramization::Existential>(manager, true));
    pipeline.add(std::make_unique<diagramization::ArrayElimination>());
    auto empty = a.point(points, {});
    auto reduced = pipeline.reduce(ice::DatapointConstraints{points.get_implication({}, empty)}).front();
    check(reduced->datapoints().size() == 1 && z3::eq(reduced->formula(), reduced->datapoints().front()->constant()),
          "An empty binder list must emit one unchanged tuple");
    ice::Hypothesis hypothesis{{a.predicate, {a.predicate, a.context.Bool.True()}}};
    pipeline.lift(hypothesis);
    a.check_label(hypothesis.at(a.predicate).body(), empty, true);
  }

} // namespace

int main() {
  check_projection(tf::Quantifier::forall);
  check_projection(tf::Quantifier::exists);
  check_implication();
  check_zero_indices();
  check_composition();
  check_refinement();
  check_mixed("forall&exists");
  check_mixed("forall|exists");
  check_nested("forall.exists");
  check_nested("exists.forall");
  check_selected_arrays();
  check_aggregation();
  check_quantified_aggregation();
  check_endpoints();
  check_endpoint_order(false);
  check_endpoint_order(true);
  check_endpoint_replay();
}
