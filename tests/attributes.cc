//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include <algorithm>
#include <stdexcept>
#include <vector>
#include "tapis/engines/attributes/attribute_synthesizer.hh"
#include "tapis/engines/attributes/domains/difference.hh"
#include "tapis/engines/attributes/program_term_analysis.hh"
#include "tapis/engines/hornice/qdt/quantifier.hh"
#include "tapis/options.hh"

namespace {

  namespace tf = termface::core;
  namespace ice = tapis::HornICE;
  namespace qdt = ice::qdt;

  void check(bool result, const char *description) {
    if(!result) { throw std::runtime_error(description); }
  }

  void check_patterns_and_aliases() {
    tf::Context context;
    auto integer = context.Int.sort();
    auto array = context.SizedArray.constant("a", integer);
    auto i = context.Int.constant("i"), j = context.Int.constant("j");
    auto zero = context.Int.value("0")->expr(), five = context.Int.value("5")->expr();
    tapis::Predicate p(context.UF.constant("P", {array->sort(), integer, integer}, context.Bool.sort()));
    auto guard = context.le(context.SizedArray.select(array, context.add(j, five), zero),
                            context.SizedArray.select(array, j, zero));
    tapis::Assertion fact(tapis::CHCClause{{array, i, j}, guard, {}, p.apply({array, i, j})});
    tapis::Problem problem(context, {p}, {fact});
    auto predicate = &problem.predicates().front();
    const auto &parameters = predicate->parameters();

    auto &options = tapis::get_options().ice.learner;
    auto saved = options;
    options.attr_from_program = true;
    options.index_domains = {tapis::AttributeDomain::Equality};
    options.data_domains.clear();
    qdt::ProgramTermAnalysis analysis(problem);
    check(analysis.patterns().size() == 1, "Expected one program comparison");
    const auto &pattern = analysis.patterns().front();
    check(pattern.indices.empty() && pattern.data.size() == 2 && pattern.data[0] != pattern.data[1],
          "Two reads of one array must have independent data placeholders");

    qdt::QuantifierManager manager(problem, 2);
    auto x = manager.quantifiers(predicate)[0]->accessor, y = manager.quantifiers(predicate)[1]->accessor;
    tapis::LearningView view({parameters[1], x, y}, {tapis::index_bucket, tapis::data_bucket, tapis::data_bucket});
    view.aliases.emplace(parameters[2], parameters[1]);
    qdt::AttributeSynthesizer synthesizer(manager, {{predicate, view}});
    check(synthesizer.initial_value_bound() == 6, "Lost the largest index literal");
    const auto &tests = synthesizer.attributes().at(predicate);
    auto projected = context.eq(context.add(parameters[1], five), parameters[1]);
    std::vector<tf::Expr> expected{projected, context.le(x, x), context.le(y, x), context.le(x, y), context.le(y, y)};
    check(tests.size() == expected.size(), "Missing or duplicate pattern instances");
    for(std::size_t k = 0; k < tests.size(); ++k) {
      check(tests[k]->constraint()->sy_equals(expected[k]), "Changed the order of index and pattern tests");
    }

    // Restoring j must re-project the original j + 5, discarding the old i + 5.
    view.aliases.clear();
    view.dimensions.push_back(parameters[2]);
    view.buckets.push_back(tapis::index_bucket);
    synthesizer.reset({{predicate, view}});
    const auto &restored = synthesizer.attributes().at(predicate);
    auto current = context.eq(context.add(parameters[2], five), parameters[1]);
    check(!restored.empty() && restored.front()->constraint()->sy_equals(current), "Reused a stale index projection");
    check(std::none_of(restored.begin(), restored.end(),
                       [&](auto test) { return test->constraint()->sy_equals(projected); }),
          "Retained attributes from an obsolete learning view");
    options = saved;
  }

  void check_property_projection() {
    tf::Context context;
    auto array = context.SizedArray.constant("a", context.Int.sort());
    auto k = context.Int.constant("k");
    auto zero = context.Int.value("0")->expr(), one = context.Int.value("1")->expr();
    tapis::Predicate p(context.UF.constant("P", {array->sort()}, context.Bool.sort()));
    auto comparison =
            context.le(context.SizedArray.select(array, k, zero), context.SizedArray.select(array, one, zero));
    tapis::Assertion fact(tapis::CHCClause{{array}, context.forall({k}, comparison), {}, p.apply({array})});
    tapis::Problem problem(context, {p}, {fact});
    auto predicate = &problem.predicates().front();
    auto &options = tapis::get_options().ice.learner;
    auto saved = options;
    options.attr_from_program = false;
    options.attr_from_spec = true;
    options.index_domains.clear();
    options.data_domains.clear();

    qdt::QuantifierManager manager(problem, 1);
    auto first = manager.quantifiers(predicate).front()->quantifier;
    tapis::LearningView view({first}, {tapis::index_quantifier_bucket});
    qdt::AttributeSynthesizer synthesizer(manager, {{predicate, view}});
    auto mentions = [&](const tf::Expr &index) {
      const auto &tests = synthesizer.attributes().at(predicate);
      return std::any_of(tests.begin(), tests.end(), [&](auto test) {
        auto variables = context.free_variables(test->constraint());
        return std::find(variables.begin(), variables.end(), index) != variables.end();
      });
    };
    check(mentions(first), "Failed to seed a specification attribute");
    // Disable collection so only the specification extracted before reset can supply the new test.
    options.attr_from_spec = false;
    manager.increase(1);
    auto second = manager.quantifiers(predicate).back()->quantifier;
    view.dimensions.push_back(second);
    view.buckets.push_back(tapis::index_quantifier_bucket);
    synthesizer.reset({{predicate, view}});
    check(mentions(first) && mentions(second), "Failed to project the specification after quantifier refinement");
    options = saved;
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
    ice::AttributeManager manager;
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
  check_patterns_and_aliases();
  check_property_projection();
  check_refinement();
  check_difference_bounds();
}
