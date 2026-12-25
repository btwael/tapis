//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include <sstream>
#include <stdexcept>
#include "tapis/pass.hh"
#include "tapis/preprocessing/predicate_pruning.hh"
#include "tapis/io/smtlib.hh"

namespace {

  namespace tf = termface::core;

  void check(bool result, const char *description) {
    if(!result) { throw std::runtime_error(description); }
  }

  template<typename Action>
  void expect_invalid(Action action) {
    try {
      action();
    } catch(const std::invalid_argument &) { return; }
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
      problem.set_preanalysis({{{symbol, context.Bool.True()}, {flag, context.Bool.True()}}, true, false, true});
    });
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
    check(script.find("define-fun-rec") == std::string::npos, "Exported unused aggregate definitions");
    check(script.find("(declare-fun done () Bool)") != std::string::npos, "Missing nullary declaration");
    check(script.find("(div |let| (- 2))") != std::string::npos, "Incorrect integer division or quoting");
    check(script.find("(assert (=> done false))") != std::string::npos, "Incorrect ground query");
    expect_invalid([&] { tapis::write_smtlib(tapis::Problem(context, {}, {tapis::Assertion(guard)}), out); });
  }

  void check_aggregate_export() {
    tf::Context context;
    auto a = context.SizedArray.constant("a", context.Int.sort());
    auto i = context.Int.constant("!sum.prefix!0");
    auto j = context.Int.constant("!count.prefix!0");
    auto zero = context.Int.value("0")->expr();
    auto sum = context.SizedArray.sum(a, zero, i);
    auto count = context.SizedArray.count(a, j, i, sum);
    auto guard = context.eq(sum, count);
    tapis::Assertion query(tapis::CHCClause{{a, i, j}, guard, {}, context.Bool.False()});
    std::ostringstream out;
    tapis::write_smtlib(tapis::Problem(context, {}, {query}), out);
    auto script = out.str();
    for(auto prefix: {"!sum.prefix!", "!count.prefix!"}) {
      auto declaration = std::string("(define-fun-rec ") + prefix;
      auto pos = script.find(declaration);
      check(pos != std::string::npos && script.find(declaration, pos + 1) == std::string::npos,
            "Expected one definition per aggregate operator");
      check(script.find(declaration + "0 ") == std::string::npos, "An aggregate prefix captured an input variable");
    }
    check(script.find("SizedArray") == std::string::npos &&
                  script.find("(ite (= (select a i) v) 1 0)") != std::string::npos,
          "Incorrect export of nested aggregates");
  }

  void check_pruning(tf::Context &context) {
    auto p = context.Bool.constant("p");
    auto q = context.Bool.constant("q");
    auto unused = context.Bool.constant("unused");
    auto yes = context.Bool.True(), no = context.Bool.False();
    std::vector<tapis::Predicate> predicates{tapis::Predicate(p), tapis::Predicate(q), tapis::Predicate(unused)};
    std::vector<tapis::Assertion> rules;
    rules.emplace_back(tapis::CHCClause{{}, yes, {}, p});
    rules.emplace_back(tapis::CHCClause{{}, yes, {p}, q});
    rules.emplace_back(tapis::CHCClause{{}, yes, {q}, p});
    rules.emplace_back(tapis::CHCClause{{}, yes, {q}, no});
    rules.emplace_back(tapis::CHCClause{{}, yes, {}, unused});
    rules.emplace_back(tapis::CHCClause{{}, no, {unused}, p});
    tapis::ProblemPipeline pipeline(tapis::Problem(context, std::move(predicates), std::move(rules)));
    pipeline.transform(std::make_unique<tapis::preprocessing::PredicatePruning>());
    check(pipeline.problem().assertions().size() == 4 && pipeline.problem().predicates().size() == 2 &&
                  !pipeline.problem().find_predicate(unused),
          "Incorrect slice for mutually recursive clauses");
    auto solution = pipeline.lift({{p, yes}, {q, yes}});
    check(solution.at(unused)->sy_equals(yes), "Missing interpretation for a discarded predicate");

    tapis::preprocessing::PredicatePruning slice;
    tapis::Problem raw(context, {}, {tapis::Assertion(yes)});
    expect_invalid([&] { slice.transform(raw); });
  }

  void check_forward_pruning(tf::Context &context) {
    auto ready = context.Bool.constant("ready"), done = context.Bool.constant("done");
    auto blocked = context.Bool.constant("blocked");
    auto yes = context.Bool.True(), no = context.Bool.False();
    std::vector<tapis::Predicate> predicates{tapis::Predicate(ready), tapis::Predicate(done),
                                             tapis::Predicate(blocked)};
    std::vector<tapis::Assertion> rules;
    rules.emplace_back(tapis::CHCClause{{}, yes, {}, ready});
    rules.emplace_back(tapis::CHCClause{{}, yes, {ready, ready}, done});
    rules.emplace_back(tapis::CHCClause{{}, no, {}, blocked});
    rules.emplace_back(tapis::CHCClause{{}, yes, {blocked}, blocked});
    rules.emplace_back(tapis::CHCClause{{}, yes, {ready, blocked}, no});
    rules.emplace_back(tapis::CHCClause{{}, yes, {done}, no});
    rules.emplace_back(tapis::CHCClause{{}, yes, {}, no});
    tapis::ProblemPipeline pipeline(tapis::Problem(context, std::move(predicates), std::move(rules)));
    pipeline.transform(std::make_unique<tapis::preprocessing::PredicatePruning>());
    pipeline.analyze(tapis::ProblemAnalysis());
    const auto &problem = pipeline.problem();
    check(problem.info()->queries == 2 && problem.assertions().size() == 4 && !problem.find_predicate(blocked),
          "Lost a repeated premise or kept a query with an unreachable premise");
    check(pipeline.source_problem().assertions().size() == 7 && pipeline.source_problem().find_predicate(blocked),
          "Pruning modified the input problem");
    check(pipeline.lift({{ready, yes}, {done, yes}}).at(blocked)->sy_equals(no),
          "An unseeded cycle must lift to false");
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

} // namespace

int main() {
  tf::Context context;
  check_problem(context);
  check_pruning(context);
  check_forward_pruning(context);
  check_pipeline(context);
  check_export(context);
  check_aggregate_export();
}
