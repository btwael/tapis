//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include <initializer_list>
#include <memory>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>
#include "termface/solvers/z3/solver.hh"
#include "tapis/diagramization/array_elimination.hh"
#include "tapis/diagramization/composition.hh"
#include "tapis/diagramization/equality.hh"
#include "tapis/diagramization/existential.hh"
#include "tapis/diagramization/pipeline.hh"
#include "tapis/diagramization/universal.hh"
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
}
