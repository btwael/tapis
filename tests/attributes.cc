//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include <algorithm>
#include <stdexcept>
#include <vector>
#include "tapis/engines/attributes/attribute_synthesizer.hh"
#include "tapis/engines/attributes/program_term_analysis.hh"
#include "tapis/engines/hornice/qdt/quantifier.hh"
#include "tapis/options.hh"

namespace {

  namespace tf = termface::core;
  namespace qdt = tapis::HornICE::qdt;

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

} // namespace

int main() {
  check_patterns_and_aliases();
  check_property_projection();
}
