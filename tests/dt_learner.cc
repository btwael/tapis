//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include <algorithm>
#include <stdexcept>
#include "tapis/attributes/attribute_manager.hh"
#include "tapis/attributes/attribute_source.hh"
#include "tapis/dt/learner.hh"

namespace {

  namespace attr = tapis::attributes;
  namespace ice = tapis::ice;

  void check(bool result, const char *description) {
    if(!result) { throw std::runtime_error(description); }
  }

  //*-- RefiningSource
  /// Initially expose only the first Boolean parameter. Offer the second on demand.
  struct RefiningSource: attr::AttributeSource {
    explicit RefiningSource(const tapis::Predicate &p) { manager.get_attribute(&p, p.parameters()[0]); }

    attr::AttributeManager manager;
    attr::UnresolvedGroups request;

    //*- properties

    const attr::Attributes &attributes() const override { return manager.attributes(); }

    //*- methods

    bool refine(const attr::UnresolvedGroups &groups) override {
      check(request.empty() && groups.size() == 1, "Unexpected refinement request");
      request = groups;
      auto predicate = groups.begin()->first;
      manager.get_attribute(predicate, predicate->parameters()[1]);
      return true;
    }
  };

} // namespace

int main() {
  termface::core::Context context;
  auto boolean = context.Bool.sort();
  tapis::Predicate p(context.UF.constant("P", {boolean, boolean}, boolean));
  z3::context solver;
  ice::DatapointManager points(solver);
  auto point = [&](bool x, bool y) {
    return points.get_concrete_datapoint(&p, {context.Bool.value(x), context.Bool.value(y)});
  };
  auto a = point(false, false), b = point(false, true), c = point(true, true);
  auto positive = points.get_implication({}, b);
  auto negative = points.get_implication({a}, nullptr);

  attr::AttributeManager fixed;
  fixed.get_attribute(&p, p.parameters()[0]);
  tapis::dt::Learner learner(solver, fixed);
  check(learner.add_constraints({positive, points.get_implication({a}, b)}) && learner.learn(),
        "Failed to learn the initial sample");
  check(learner.sample().classification(a) == ice::Classification::unknown, "A trial label escaped into the sample");
  check(learner.add_constraints({negative}) && !learner.learn() && learner.sample().is_consistent(),
        "Confused an insufficient fixed vocabulary with inconsistent constraints");
  check(!learner.add_constraints({points.get_implication({}, a)}), "Accepted contradictory labels");
  learner.reset();
  check(learner.sample().datapoints().empty() && learner.sample().constraints().empty(), "Reset kept stale examples");
  check(learner.add_constraints({negative, points.get_implication({}, c)}), "Reset kept an inconsistent solver");
  auto reused = learner.learn();
  check(reused && reused->at(&p).body()->sy_equals(p.parameters()[0]), "Lost the fixed attributes on reset");

  RefiningSource source(p);
  tapis::dt::Learner adaptive(solver, source);
  check(adaptive.add_constraints({positive, points.get_implication({}, c)}) && adaptive.learn() &&
                source.request.empty(),
        "Refined a separable sample");
  check(adaptive.add_constraints({negative}), "Rejected a consistent increment");
  auto result = adaptive.learn();
  check(result && result->at(&p).body()->sy_equals(p.parameters()[1]), "Failed to retry with the added attribute");
  const auto &groups = source.request.at(&p);
  ice::Datapoints tied{a, b};
  check(groups.size() == 1 && std::is_permutation(groups[0].begin(), groups[0].end(), tied.begin(), tied.end()),
        "Refinement received points outside the unresolved group");

  // The new points can reuse the addresses of points in the previous sample.
  learner.reset();
  adaptive.reset();
  source.request.clear();
  points.clear();
  auto x = point(true, false), y = point(false, true);
  check(learner.add_constraints({points.get_implication({}, x), points.get_implication({y}, nullptr)}),
        "Failed to replace the sample");
  auto replacement = learner.learn();
  check(replacement && replacement->at(&p).body()->sy_equals(p.parameters()[0]),
        "Reused an evaluation from the previous sample");
}
