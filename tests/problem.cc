//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include <sstream>
#include <stdexcept>
#include "hcvc/clause/set.hh"
#include "hcvc/program/variable.hh"
#include "tapis/hcvc_to_problem.hh"
#include "tapis/pass.hh"
#include "tapis/problem_io.hh"

namespace {

  namespace tf = termface::core;

  void check(bool result, const char *description) {
    if(!result) {
      throw std::runtime_error(description);
    }
  }

  template<typename Action>
  void expect_invalid(Action action) {
    try {
      action();
    } catch(const std::invalid_argument &) {
      return;
    }
    throw std::runtime_error("Expected invalid problem input to be rejected");
  }

  void check_problem(tf::Context &context) {
    auto integer = context.Int.sort();
    auto symbol = context.UF.constant("P", {integer}, context.Bool.sort());
    tapis::Predicate predicate(symbol);
    auto flag = context.Bool.constant("flag");
    tapis::Predicate nullary(flag);

    auto parameters = predicate.parameters();
    predicate.set_view({{}});
    check(predicate.view().dimensions.empty() && predicate.parameters() == parameters, "View changed signature");
    check(nullary.apply({}) == flag, "Nullary predicate was not a Boolean constant");

    auto x = context.Int.constant("x");
    auto atom = predicate.apply({x});
    auto fact = tapis::Assertion(tapis::CHCClause{{x}, context.Bool.True(), {}, atom});
    auto query = tapis::Assertion(tapis::CHCClause{{x}, context.Bool.True(), {atom, flag}, context.Bool.False()});
    tapis::Problem problem(context, {predicate, nullary}, {fact, query});
    tapis::ProblemAnalysis().run(problem);
    const auto &info = problem.info().value();
    check(info.is_chc && !info.is_linear && info.facts == 1 && info.rules == 0 && info.queries == 1,
          "Incorrect clause counts");
    check(fact.chc()->is_fact() && fact.formula()->is_quantified(), "Expected a universally closed fact");
    check(query.chc()->is_query() && !query.chc()->is_linear(), "Expected a nonlinear query");
    check(problem.find_predicate(symbol) == &problem.predicates().front(), "Predicate lookup failed");
    check(problem.find_predicate(context.Bool.constant("flag")) == nullptr, "Predicate lookup used the name");
    check(!tapis::Assertion(flag).chc(), "A raw assertion has no clause decomposition");

    tf::Context other;
    expect_invalid([&] { predicate.apply({nullptr}); });
    expect_invalid([&] { predicate.apply({other.Int.constant("x")}); });
    expect_invalid([&] { tapis::Problem(context, {predicate}, {query}); });
    expect_invalid([&] {
      tapis::Assertion open(tapis::CHCClause{{}, context.Bool.True(), {}, atom});
      tapis::Problem(context, {predicate}, {open});
    });
  }

  void check_export(tf::Context &context) {
    auto x = context.Int.constant("let");
    auto zero = context.Int.value("0")->expr();
    auto negative = context.Int.value("-2")->expr();
    auto guard = context.eq(context.div(x, negative), zero);
    tapis::Predicate p(context.Bool.constant("done"));
    tapis::Assertion fact(tapis::CHCClause{{x}, guard, {}, p.apply({})});
    tapis::Assertion query(tapis::CHCClause{{}, context.Bool.True(), {p.apply({})}, context.Bool.False()});
    tapis::Problem problem(context, {p}, {fact, query});
    std::ostringstream out;
    tapis::write_smtlib(problem, out);
    auto script = out.str();
    check(script.find("(declare-fun done () Bool)") != std::string::npos, "Missing nullary declaration");
    check(script.find("(div |let| (- 2))") != std::string::npos, "Incorrect integer division or quoting");
    check(script.find("(assert (=> done false))") != std::string::npos, "Incorrect ground query");
    expect_invalid([&] { tapis::write_smtlib(tapis::Problem(context, {}, {tapis::Assertion(guard)}), out); });
  }

  void check_translation(tf::Context &context) {
    hcvc::Context source;
    auto &types = source.type_manager();
    hcvc::Variable n("n", types.uint_type(), source);
    hcvc::Variable input(".a", types.get_array_type(types.int_type()), source, true);
    hcvc::Variable output("a", input.type(), source);
    input.carry_size_variable(&n);
    output.carry_size_variable(&n);
    hcvc::InvariantPredicate pred("arrays", {&input, &n, &output});
    auto a = hcvc::VariableConstant::create(&output, 0, source);
    auto size = hcvc::VariableConstant::create(&n, 0, source);
    auto atom = std::make_shared<hcvc::PredicateApplication>(&pred, std::vector<hcvc::Expr>{a, size, a}, source);
    hcvc::Clause fact({}, {}, atom, source);
    hcvc::Clause query({atom}, {}, std::nullopt, source);
    hcvc::ClauseSet clauses;
    clauses.add(&fact);
    clauses.add(&query);
    auto problem = tapis::to_problem(clauses, context);
    tapis::ProblemAnalysis().run(problem);
    check(problem.info()->theories.contains(tapis::Theory::array), "Missing array theory");
    const auto &p = problem.predicates().at(0);
    check(p.parameter_info(0).is_shadow && p.parameter_info(1).is_unsigned, "Lost parameter annotations");
    check(p.parameters().size() == 3 && p.parameters()[0]->sort()->is_sized_array() &&
          p.parameters()[2]->sort()->is_sized_array(), "Lost a named bound or a sized parameter");
    check(p.length(0) && !p.length(1) && p.length(2) && p.length(0) != p.length(2),
          "Each array needs its own size expression");
    tf::Expr previous;
    for(const auto &assertion: problem.assertions()) {
      const auto &clause = assertion.chc().value();
      check(clause.variables.size() == 2, "Incorrect universal closure");
      auto app = std::dynamic_pointer_cast<tf::UFAppExpr>(clause.is_query() ? clause.body.at(0) : clause.head);
      check(app && app->uf() == p.symbol(), "Predicate symbol was recreated");
      check(app->arguments()[0] == app->arguments()[2], "Repeated argument was not shared");
      auto length = context.SizedArray.size(app->arguments()[0]);
      check(clause.guard->sy_equals(context.eq(length, app->arguments()[1])),
            "Lost the relation between the array and the named bound");
      check(previous != app->arguments()[0], "SSA symbol leaked between clauses");
      previous = app->arguments()[0];
    }
  }

  void check_synthetic_length(tf::Context &context) {
    hcvc::Context source;
    auto &types = source.type_manager();
    hcvc::Variable length(".a!size", types.int_type(), source, true);
    hcvc::Variable array("a", types.get_array_type(types.bool_type()), source);
    array.carry_size_variable(&length);
    hcvc::InvariantPredicate pred("fixed", {&array, &length});
    auto a = hcvc::VariableConstant::create(&array, 0, source);
    auto n = hcvc::VariableConstant::create(&length, 0, source);
    auto three = hcvc::IntegerLiteral::get("3", types.int_type(), source);
    auto atom = std::make_shared<hcvc::PredicateApplication>(&pred, std::vector<hcvc::Expr>{a, n}, source);
    hcvc::Clause fact({}, {source.apply("=", {n, three})}, atom, source);
    hcvc::ClauseSet clauses;
    clauses.add(&fact);
    auto problem = tapis::to_problem(clauses, context);
    const auto &p = problem.predicates().front();
    const auto &clause = *problem.assertions().front().chc();
    check(p.parameters().size() == 1 && p.length(0) && tapis::arguments_of(clause.head).size() == 1,
          "The synthetic length remained in the signature");
    check(clause.variables.size() == 1 && clause.variables[0]->sort()->is_sized_array(),
          "The synthetic length remained in the clause");
    auto size = context.SizedArray.size(clause.variables[0]);
    check(clause.guard->sy_equals(context.eq(size, context.Int.value("3")->expr())), "Lost fixed array length");
    std::ostringstream out;
    tapis::write_smtlib(problem, out);
    check(out.str().find("(Array Int Bool) Int") != std::string::npos &&
          out.str().find("SizedArray") == std::string::npos, "Expected standard SMT-LIB array and length sorts");
  }

  //*-- Rename
  /// Rename the only predicate in a single-fact problem, including its formal parameter.
  class Rename: public tapis::TransformationPass {
  public:
    tapis::Problem transform(const tapis::Problem &problem) override {
      auto &context = problem.context();
      const auto &original = problem.predicates().at(0);
      _before = original.symbol();
      _parameter = original.parameters().at(0);
      _after = context.fresh_constant("renamed", _before->sort());
      tapis::Predicate renamed(_after);
      _replacement = renamed.parameters().at(0);
      auto clause = problem.assertions().at(0).chc().value();
      clause.head = renamed.apply(clause.variables);
      return tapis::Problem(context, {renamed}, {tapis::Assertion(std::move(clause))});
    }

    tapis::Solution lift(tapis::Solution solution) const override {
      auto body = _before->context().substitute_free_constants(solution.at(_after), {{_replacement, _parameter}});
      return {{_before, body}};
    }

  private:
    tf::Expr _before, _after, _parameter, _replacement;
  };

  void check_pipeline(tf::Context &context) {
    auto x = context.Int.constant("x");
    auto zero = context.Int.value("0")->expr();
    tapis::Predicate p(context.UF.constant("initial", {x->sort()}, context.Bool.sort()));
    tapis::Assertion fact(tapis::CHCClause{{x}, context.ge(x, zero), {}, p.apply({x})});
    tapis::ProblemPipeline pipeline(tapis::Problem(context, {p}, {fact}));
    pipeline.analyze(tapis::ProblemAnalysis());
    check(pipeline.problem().info()->facts == 1, "Missing analysis result");
    pipeline.transform(std::make_unique<Rename>());
    check(!pipeline.problem().info(), "New problem inherited stale analysis");
    pipeline.transform(std::make_unique<Rename>());
    const auto &q = pipeline.problem().predicates().at(0);
    auto solution = pipeline.lift({{q.symbol(), context.ge(q.parameters().at(0), zero)}});
    check(solution.at(p.symbol())->sy_equals(context.ge(p.parameters().at(0), zero)), "Incorrect hypothesis lift");
  }

}

int main() {
  tf::Context context;
  check_problem(context);
  check_translation(context);
  check_synthetic_length(context);
  check_pipeline(context);
  check_export(context);
}
