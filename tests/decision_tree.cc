//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include <algorithm>
#include <stdexcept>
#include <variant>
#include <vector>
#include "tapis/engines/attributes/attribute_synthesizer.hh"
#include "tapis/engines/attributes/domains/difference.hh"
#include "tapis/engines/hornice/qdt/decision_tree.hh"
#include "tapis/engines/hornice/qdt/quantifier.hh"
#include "tapis/options.hh"

namespace {

  namespace tf = termface::core;
  namespace ice = tapis::HornICE;
  namespace qdt = ice::qdt;

  void check(bool result, const char *description) {
    if(!result) { throw std::runtime_error(description); }
  }

  //*-- Fixture
  struct Fixture {
    tf::Context context;
    tf::Sort boolean = context.Bool.sort();
    tapis::Predicate p{context.UF.constant("P", {boolean, boolean, boolean}, boolean)};
    tapis::Predicate q{context.UF.constant("Q", {boolean}, boolean)};
    z3::context z3_context;
    ice::DatapointManager points{z3_context};
    ice::DatapointSet sample{z3_context};
    qdt::AttributeManager manager;
    qdt::Attributes attributes{{&p, {}}, {&q, {}}};

    //*- methods

    const ice::Datapoint *point(bool x, bool y) {
      return points.get_concrete_datapoint(&p,
                                           {context.Bool.value(x), context.Bool.value(y), context.Bool.value(false)});
    }

    const qdt::Attribute *test(std::size_t index) { return manager.get_attribute(&p, p.parameters().at(index)); }

    qdt::TreeResult learn() { return qdt::DecisionTree{}.learn(sample, attributes); }
  };

  void check_zero_gain() {
    Fixture f;
    auto a = f.point(false, false), b = f.point(false, true), c = f.point(true, false), d = f.point(true, true);
    check(f.sample.add_constraints({f.points.get_implication({a}, nullptr), f.points.get_implication({}, b),
                                    f.points.get_implication({}, c), f.points.get_implication({d}, nullptr)}),
          "Inconsistent XOR sample");

    auto constant = f.test(2);
    f.attributes[&f.p] = {f.test(0)};
    auto groups = std::get<qdt::UnresolvedGroups>(f.learn());
    check(groups.at(&f.p).size() == 2, "Merged distinct unresolved signatures");

    // Both useful first splits have zero gain. The third parameter is constant on the sample.
    f.attributes[&f.p] = {constant, f.test(0), f.test(1)};
    auto tree = std::get<qdt::TreeFormulas>(f.learn()).at(&f.p);
    auto variables = f.context.free_variables(tree);
    check(std::find(variables.begin(), variables.end(), f.p.parameters()[2]) == variables.end(),
          "Selected a test with an empty branch");
    for(auto point: {a, b, c, d}) {
      auto expected = f.context.Bool.value(point == b || point == c);
      check(f.context.eval(tree, point->values())->sy_equals(expected->expr()), "Failed to learn XOR");
    }
  }

  void check_unknown_gain() {
    Fixture f;
    auto a = f.point(false, true), b = f.point(true, true), u = f.point(false, false), v = f.point(true, false);
    check(f.sample.add_constraints({f.points.get_implication({}, a), f.points.get_implication({}, b),
                                    f.points.get_implication({u, v}, nullptr)}),
          "Inconsistent gain sample");
    // Ignoring the two unknowns in child entropy makes both tests appear perfect.
    f.attributes[&f.p] = {f.test(0), f.test(1)};
    auto tree = std::get<qdt::TreeFormulas>(f.learn()).at(&f.p);
    check(f.context.free_variables(tree) == std::vector<tf::Expr>{f.p.parameters()[1]},
          "Failed to isolate the two unknowns in one split");
    check(f.sample.sat({u}, ice::Classification::positive) && f.sample.sat({v}, ice::Classification::positive),
          "Leaf decisions escaped the working copy");
  }

  void check_constant_branches() {
    Fixture f;
    auto a = f.point(false, false), b = f.point(false, true), c = f.point(true, false), d = f.point(true, true);
    check(f.sample.add_constraints({f.points.get_implication({a}, nullptr), f.points.get_implication({}, b),
                                    f.points.get_implication({}, c), f.points.get_implication({}, d)}),
          "Inconsistent disjunction sample");
    f.attributes[&f.p] = {f.test(0), f.test(1)};
    auto tree = std::get<qdt::TreeFormulas>(f.learn()).at(&f.p);
    auto expected = f.context.Or(f.p.parameters()[0], f.p.parameters()[1]);
    check(tree->sy_equals(expected), "Repeated the guard of a constant branch");
  }

  void check_joint_insufficiency() {
    Fixture f;
    auto p0 = f.point(false, false), p1 = f.point(true, false);
    auto q0 = f.points.get_concrete_datapoint(&f.q, {f.context.Bool.value(false)});
    auto q1 = f.points.get_concrete_datapoint(&f.q, {f.context.Bool.value(true)});
    // P and Q can each be uniform in isolation, but cannot both be uniform.
    auto constraint = (p0->constant() != q0->constant()) && (p1->constant() == q1->constant());
    check(f.sample.add_constraint(f.points.get_constraint({p0, p1, q0, q1}, constraint)), "Invalid joint sample");
    auto groups = std::get<qdt::UnresolvedGroups>(f.learn());
    check(groups.size() == 2 && groups.at(&f.p).size() == 1 && groups.at(&f.q).size() == 1,
          "Lost a predicate involved in joint insufficiency");
    for(auto predicate: {&f.p, &f.q}) {
      const auto &group = groups.at(predicate).front();
      check(group.size() == 2 && group[0]->predicate() == predicate && group[1]->predicate() == predicate,
            "Reported the wrong unresolved datapoints");
    }
    check(f.sample.sat({p0, p1}, ice::Classification::positive) &&
                  f.sample.sat({q0, q1}, ice::Classification::positive),
          "Conflicting equalities escaped the working copy");
    f.attributes[&f.p] = {f.test(0)};
    check(std::holds_alternative<qdt::TreeFormulas>(f.learn()), "Failed to refine a joint conflict");
  }

  void check_global_forcing() {
    Fixture f;
    auto a = f.point(false, false), b = f.point(true, true), u = f.point(true, false);
    auto q = f.points.get_concrete_datapoint(&f.q, {f.context.Bool.value(true)});
    check(f.sample.add_constraints({f.points.get_implication({a}, nullptr), f.points.get_implication({}, b),
                                    f.points.get_implication({q}, u)}),
          "Inconsistent implication sample");
    // Before Q is forced true, the second parameter wins. Propagating Q first makes the first parameter perfect.
    f.attributes[&f.p] = {f.test(0), f.test(1)};
    auto trees = std::get<qdt::TreeFormulas>(f.learn());
    check(trees.at(&f.q)->sy_equals(f.context.Bool.True()) &&
                  f.context.free_variables(trees.at(&f.p)) == std::vector<tf::Expr>{f.p.parameters()[0]},
          "Split P before propagating a uniform choice for Q");
    check(f.sample.classification(u) == ice::Classification::unknown &&
                  f.sample.sat({q}, ice::Classification::negative),
          "A propagated label escaped the working copy");

    check(!f.sample.add_constraint(f.points.get_implication({}, a)), "Missed a contradictory unit");
    check(std::holds_alternative<qdt::InconsistentSample>(f.learn()), "Confused inconsistency with missing attributes");
  }

  void check_refinement() {
    tf::Context context;
    tapis::Predicate data(context.UF.constant("P", {context.Int.sort()}, context.Bool.sort()));
    tapis::Predicate index(context.UF.constant("Q", {context.Int.sort()}, context.Bool.sort()));
    tapis::Problem problem(context, {data, index}, {});
    auto p = &problem.predicates()[0], q = &problem.predicates()[1];
    tapis::LearningViews views{{p, {p->parameters(), {tapis::data_bucket}}},
                               {q, {q->parameters(), {tapis::index_bucket}}}};
    qdt::QuantifierManager manager(problem, 1);
    auto &options = tapis::get_options().ice.learner;
    auto saved = options;
    options.data_domains = {tapis::AttributeDomain::Kmod0};
    options.index_domains = {tapis::AttributeDomain::Interval};
    qdt::AttributeSynthesizer synthesizer(manager, views);
    options = saved;

    z3::context z3_context;
    ice::DatapointManager points(z3_context);
    auto point = [&](const tapis::Predicate *predicate, const char *value) {
      return points.get_concrete_datapoint(predicate, {context.Int.value(value)});
    };
    auto separates = [&](const ice::Datapoint *a, const ice::Datapoint *b) {
      const auto &tests = synthesizer.attributes().at(a->predicate());
      return std::any_of(tests.begin(), tests.end(),
                         [&](auto test) { return test->satisfied_by(a) != test->satisfied_by(b); });
    };

    auto one = point(p, "1"), minus_one = point(p, "-1"), seven = point(p, "7");
    auto five = point(q, "5"), six = point(q, "6");
    auto initial = synthesizer.attributes().at(q);
    check(!synthesizer.refine({{p, {{one, minus_one}}}}), "Divisibility cannot distinguish opposite integers");
    // The first distinguishing divisor is 7. Earlier batches leave both points tied.
    check(!separates(one, seven), "Unexpected initial divisibility split");
    check(synthesizer.refine({{p, {{one, seven}}}}) && separates(one, seven),
          "Stopped before reaching a distinguishing divisor");
    check(synthesizer.attributes().at(q) == initial, "Expanded an unrelated predicate");
    auto zero = point(p, "0"), multiple = point(p, "420");
    check(!separates(zero, multiple) && synthesizer.refine({{p, {{zero, multiple}}}}) && separates(zero, multiple),
          "Failed to separate zero from a multiple of all known divisors");
    check(!separates(five, six), "Unexpected initial interval split");
    check(synthesizer.refine({{q, {{five, six}}}}) && separates(five, six),
          "Stopped before reaching a distinguishing interval bound");
    auto large = point(q, "100000001"), previous = point(q, "100000000");
    auto count = synthesizer.attributes().at(q).size();
    check(synthesizer.refine({{q, {{large, previous}}}}) && separates(large, previous),
          "Failed to separate two large adjacent integers");
    check(synthesizer.attributes().at(q).size() - count <= 5, "Enumerated all intervening bounds");
  }

  void check_difference_bounds() {
    tf::Context context;
    auto integer = context.Int.sort();
    tapis::Predicate p(context.UF.constant("P", {integer, integer}, context.Bool.sort()));
    qdt::AttributeManager manager;
    qdt::DifferenceBoundEnumerator differences(&p, p.parameters(), manager, context);
    differences.enumerate();

    z3::context z3_context;
    ice::DatapointManager points(z3_context);
    auto point = [&](const char *x, const char *y) {
      return points.get_concrete_datapoint(&p, {context.Int.value(x), context.Int.value(y)});
    };
    auto a = point("2", "7"), b = point("12", "17"), c = point("12", "18");
    check(!differences.separator({a, b}), "Translating both coordinates preserves the difference");
    auto test = differences.separator({a, b, c});
    check(test && manager.get_attribute(&p, test)->separates({a, b, c}), "Missed a varying difference");
  }

} // namespace

int main() {
  check_zero_gain();
  check_unknown_gain();
  check_constant_branches();
  check_joint_insufficiency();
  check_global_forcing();
  check_refinement();
  check_difference_bounds();
}
