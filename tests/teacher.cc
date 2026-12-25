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
#include "tapis/quantifier.hh"
#include "tapis/ice/teacher/teacher.hh"
#include "tapis/options.hh"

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
  check_nonlinear_clause();
  check_unknown();
  check_guarded_antecedent();
  check_existential_head();
  check_mixed_predicate();
  check_alternation();
}
