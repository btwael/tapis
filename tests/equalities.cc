//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include <stdexcept>
#include <vector>
#include "termface/core/context.hh"
#include "hcvc/program/variable.hh"
#include "tapis/analysis/parameter_equalities.hh"
#include "tapis/engines/attributes/attribute.hh"
#include "tapis/engines/hornice/qdt/diagramization/equality.hh"

namespace {

  namespace tf = termface::core;

  void check(bool result, const char *description) {
    if(!result) {
      throw std::runtime_error(description);
    }
  }

  void check_analysis() {
    tf::Context context;
    auto x = context.Int.constant("x");
    auto y = context.Int.constant("y");
    auto z = context.Int.constant("z");
    auto a = context.Array.constant("a", context.Int.sort(), context.Int.sort());
    auto b = context.Array.constant("b", context.Int.sort(), context.Int.sort());
    auto zero = context.Int.value("0")->expr();
    auto one = context.Int.value("1")->expr();
    auto two = context.Int.value("2")->expr();
    auto difference = context.sub(x, y);
    auto lower = context.le(zero, difference);
    auto upper = context.ge(context.mul(two, context.sub(y, x)), zero);
    using Classes = std::vector<std::size_t>;
    Classes identity{0, 1, 2, 3, 4};
    auto classes = [&](const tf::Expr &invariant) {
      return tapis::analysis::parameter_equalities({x, y, z, a, b}, invariant);
    };
    check(classes(context.And(context.eq(y, z), context.And(lower, upper))) == Classes{0, 0, 0, 3, 4},
          "Expected the first class member to represent transitive equalities");
    check(classes(context.eq(context.mul(two, difference), zero)) == Classes{0, 0, 2, 3, 4},
          "Lost scaled difference equality");
    check(classes(context.And(lower, lower)) == identity, "A one-sided bound is insufficient");
    check(classes(context.Or(lower, upper)) == identity, "Used conditional bounds");
    check(classes(context.eq(difference, one)) == identity, "Merged an offset pair");
    check(classes(context.eq(context.mul(z, difference), zero)) == identity, "Used a nonlinear constraint");
    check(classes(context.eq(a, b)) == identity, "Merged array dimensions");
    check(classes(context.eq(x, context.Int.constant("y"))) == identity, "Matched a symbol by spelling");
    check(classes(context.Bool.False()) == identity, "Inferred aliases in an unreachable state");
  }

  void check_projection() {
    namespace ice = tapis::HornICE;
    namespace qdt = ice::qdt;
    hcvc::Context source;
    auto integer = source.type_manager().int_type();
    hcvc::Variable x("x", integer, source), y("y", integer, source), z("z", integer, source);
    hcvc::InvariantPredicate p("P", {&x, &y, &z}), q("Q", {&x, &y, &z});
    auto a = hcvc::VariableConstant::create(&x, 0, source);
    auto b = hcvc::VariableConstant::create(&y, 0, source);
    auto invariant = source.apply("and", {source.apply("<=", {a, b}), source.apply("<=", {b, a})});
    std::map<const hcvc::Predicate *, hcvc::Expr> invariants{{&p, invariant}, {&q, source.get_true()}};
    tapis::ParameterBuckets buckets{{&p, {tapis::index_bucket, tapis::data_bucket, tapis::mixed_bucket(2)}},
                                   {&q, {tapis::index_bucket, tapis::index_bucket, tapis::ordinary_bucket}}};
    z3::context context;
    qdt::DiagramPipeline pipeline(context);
    pipeline.add(std::make_unique<qdt::EqualityDiagramization>(invariants));
    auto views = pipeline.project_views(buckets);
    const auto &view = views.at(&p);
    check(view.dimensions == std::vector<const hcvc::Variable *>{&x, &z} && view.aliases.at(&y) == &x,
          "Did not keep the first representative");
    check(view.buckets == std::vector<tapis::BucketId>{tapis::mixed_bucket(0), tapis::mixed_bucket(1)},
          "Lost a mixed role or merged private buckets");
    check(views.at(&q).aliases.empty() && p.parameters().size() == 3, "Changed another predicate or the signature");

    ice::DatapointManager manager(context);
    auto zero = hcvc::IntegerLiteral::get("0", integer, source);
    auto one = hcvc::IntegerLiteral::get("1", integer, source);
    auto first = manager.get_datapoint(&p, {{&x, zero}, {&y, zero}, {&z, one}});
    auto second = manager.get_datapoint(&p, {{&x, one}, {&y, one}, {&z, one}});
    auto implication = manager.get_implication({first}, second);
    check(!pipeline.observe({implication}), "Rejected agreeing samples");
    auto reduced = pipeline.reduce(ice::DatapointConstraints{implication});
    const auto &points = reduced.front()->datapoints();
    check(points.size() == 2 && points[0]->values().size() == 2 && !points[0]->values().count(&y),
          "Concrete projection disagrees with the learning view");
    check(z3::eq(reduced.front()->formula(), z3::implies(points[0]->constant(), points[1]->constant())),
          "Projection changed an implication into independent labels");

    auto term = source.apply("+", {b, one});
    auto projected = qdt::project_term(view, term);
    check(projected && hcvc::get_variables(*projected) == std::set<const hcvc::Variable *>{&x},
          "An attribute still mentions an omitted parameter");
    auto constraint = qdt::project_term(view, source.apply("<=", {term, one}));
    qdt::Attribute attribute(&p, constraint.value(), 0);
    check(attribute.satisfied_by(points[0]) && !attribute.satisfied_by(points[1]),
          "Projected attribute did not evaluate on representative values");
    hcvc::Variable local("y", integer, source);
    check(!qdt::project_term(view, hcvc::VariableConstant::create(&local, 0, source)),
          "Matched an unrelated program variable by name");
    check(!qdt::project_term(view, hcvc::VariableConstant::create(&y, 1, source)),
          "Captured a different SSA version");

    auto outside = manager.get_datapoint(&p, {{&x, zero}, {&y, one}, {&z, one}});
    auto negative = manager.get_implication({outside}, nullptr);
    check(pipeline.observe({negative}), "Did not restore a distinction required by a counterexample");
    pipeline.clear();
    auto restored = pipeline.project_views(buckets);
    check(restored.at(&p).aliases.empty() && restored.at(&p).buckets == buckets.at(&p),
          "Kept stale aliases or bucket IDs");
    ice::DatapointSet replay(context);
    check(replay.add_constraints(pipeline.reduce({manager.get_implication({}, first), negative})),
          "Replay conflated an off-invariant point with a positive point");
  }

}

int main() {
  check_analysis();
  check_projection();
}
