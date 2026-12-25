//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include <algorithm>
#include <stdexcept>
#include <variant>
#include <vector>
#include "tapis/attributes/attribute_manager.hh"
#include "tapis/dt/decision_tree.hh"

namespace {

  namespace tf = termface::core;
  namespace attr = tapis::attributes;
  namespace ice = tapis::ice;
  namespace dt = tapis::dt;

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
    attr::AttributeManager manager;
    attr::Attributes attributes{{&p, {}}, {&q, {}}};

    //*- methods

    const ice::Datapoint *point(bool x, bool y) {
      return points.get_concrete_datapoint(&p,
                                           {context.Bool.value(x), context.Bool.value(y), context.Bool.value(false)});
    }

    const attr::Attribute *test(std::size_t index) { return manager.get_attribute(&p, p.parameters().at(index)); }

    dt::TreeResult learn() { return dt::DecisionTree{}.learn(sample, attributes); }
  };

  void check_zero_gain() {
    Fixture f;
    auto a = f.point(false, false), b = f.point(false, true), c = f.point(true, false), d = f.point(true, true);
    check(f.sample.add_constraints({f.points.get_implication({a}, nullptr), f.points.get_implication({}, b),
                                    f.points.get_implication({}, c), f.points.get_implication({d}, nullptr)}),
          "Inconsistent XOR sample");

    auto constant = f.test(2);
    f.attributes[&f.p] = {f.test(0)};
    auto groups = std::get<attr::UnresolvedGroups>(f.learn());
    check(groups.at(&f.p).size() == 2, "Merged distinct unresolved signatures");

    // Both useful first splits have zero gain. The third parameter is constant on the sample.
    f.attributes[&f.p] = {constant, f.test(0), f.test(1)};
    auto tree = std::get<dt::TreeFormulas>(f.learn()).at(&f.p);
    auto variables = f.context.free_variables(tree);
    check(std::find(variables.begin(), variables.end(), f.p.parameters()[2]) == variables.end(),
          "Selected a test with an empty branch");
    for(auto point: {a, b, c, d}) {
      auto expected = f.context.Bool.value(point == b || point == c);
      check(f.context.eval(tree, point->values())->sy_equals(expected->expr()), "Failed to learn XOR");
    }
  }

  void check_preferences() {
    Fixture f;
    auto a = f.point(true, false), b = f.point(false, true);
    auto either = f.points.get_constraint({a, b}, a->constant() || b->constant());
    check(f.sample.add_constraint(either), "Invalid existential sample");
    f.attributes[&f.p] = {f.test(0), f.test(1), f.test(2)};
    auto fit = [&] {
      auto result = dt::DecisionTree{}.learn(f.sample, f.attributes, {{f.test(2), f.test(0), f.test(1)}});
      return std::get<dt::TreeFormulas>(result).at(&f.p);
    };
    check(fit() == f.p.parameters()[0], "Did not choose the first feasible preference");
    check(f.sample.add_constraint(f.points.get_implication({a}, nullptr)), "Preference escaped the trial");
    check(fit() == f.p.parameters()[1], "Did not revise the witness after a negative example");
  }

  void check_unknown_gain() {
    Fixture f;
    auto a = f.point(false, true), b = f.point(true, true), u = f.point(false, false), v = f.point(true, false);
    check(f.sample.add_constraints({f.points.get_implication({}, a), f.points.get_implication({}, b),
                                    f.points.get_implication({u, v}, nullptr)}),
          "Inconsistent gain sample");
    // Ignoring the two unknowns in child entropy makes both tests appear perfect.
    f.attributes[&f.p] = {f.test(0), f.test(1)};
    auto tree = std::get<dt::TreeFormulas>(f.learn()).at(&f.p);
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
    auto tree = std::get<dt::TreeFormulas>(f.learn()).at(&f.p);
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
    auto groups = std::get<attr::UnresolvedGroups>(f.learn());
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
    check(std::holds_alternative<dt::TreeFormulas>(f.learn()), "Failed to refine a joint conflict");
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
    auto trees = std::get<dt::TreeFormulas>(f.learn());
    check(trees.at(&f.q)->sy_equals(f.context.Bool.True()) &&
                  f.context.free_variables(trees.at(&f.p)) == std::vector<tf::Expr>{f.p.parameters()[0]},
          "Split P before propagating a uniform choice for Q");
    check(f.sample.classification(u) == ice::Classification::unknown &&
                  f.sample.sat({q}, ice::Classification::negative),
          "A propagated label escaped the working copy");

    check(!f.sample.add_constraint(f.points.get_implication({}, a)), "Missed a contradictory unit");
    check(std::holds_alternative<dt::InconsistentSample>(f.learn()), "Confused inconsistency with missing attributes");
  }

} // namespace

int main() {
  check_zero_gain();
  check_preferences();
  check_unknown_gain();
  check_constant_branches();
  check_joint_insufficiency();
  check_global_forcing();
}
