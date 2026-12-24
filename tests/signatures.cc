//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include <stdexcept>
#include "tapis/analysis/stable_parameters.hh"
#include "tapis/preprocessing/invariant_strengthening.hh"
#include "tapis/preprocessing/predicate_argument_merging.hh"
#include "tapis/preprocessing/predicate_argument_slicing.hh"
#include "tapis/preprocessing/shared_predicate_factoring.hh"
#include "tapis/validation.hh"

namespace {

  namespace tf = termface::core;
  namespace pp = tapis::preprocessing;

  void check(bool result, const char *description) {
    if(!result) throw std::runtime_error(description);
  }

  void check_lift(const tapis::ProblemPipeline &pipeline, const tapis::Solution &solution) {
    check(tapis::validate_solution(pipeline.problem(), solution, 2000) == tapis::Validation::valid,
          "Invalid interpretation of the reduced problem");
    auto lifted = pipeline.lift(solution);
    check(lifted.size() == pipeline.source_problem().predicates().size(), "Leaked generated predicates");
    check(tapis::validate_solution(pipeline.source_problem(), lifted, 2000) == tapis::Validation::valid,
          "Lifted interpretation violates an original clause");
  }

  void check_validation_scope() {
    tf::Context context;
    auto flag = context.Bool.constant("flag");
    auto x = context.Int.constant("x");
    auto zero = context.Int.value("0")->expr(), one = context.Int.value("1")->expr();
    auto condition = context.eq(x, zero);
    tapis::Assertion fact(tapis::CHCClause{{x}, condition, {}, flag});
    tapis::Assertion query(tapis::CHCClause{{x}, context.eq(x, one), {flag}, context.Bool.False()});
    tapis::Problem problem(context, {tapis::Predicate(flag)}, {fact, query});
    // The clauses bind x independently. Substituting x = 0 for flag would
    // satisfy each implication separately without defining a nullary predicate.
    check(tapis::validate_solution(problem, {{flag, condition}}, 2000) == tapis::Validation::invalid,
          "A clause-local variable escaped into the solution");
    check(tapis::validate_solution(problem, {}, 2000) == tapis::Validation::invalid, "Accepted a missing definition");
    check(tapis::validate_solution(problem, {{context.Bool.constant("flag"), context.Bool.True()}}, 2000) ==
                  tapis::Validation::invalid,
          "Matched a predicate by name");

    tapis::Predicate p(context.UF.constant("P", {x->sort()}, context.Bool.sort()), {{"x"}});
    auto inner = context.Int.constant("x@0"), outsider = context.Int.constant("x@0");
    check(p.accepts_definition(context.exists({inner}, context.lt(p.parameters()[0], inner))),
          "Rejected a scoped definition with a shadowing binder");
    check(!p.accepts_definition(context.exists({inner}, context.lt(outsider, inner))),
          "An unrelated binder hid a free variable");
  }

  void check_slicing() {
    tf::Context context;
    auto integer = context.Int.sort();
    auto symbol = context.UF.constant("P", {integer, integer}, context.Bool.sort());
    tapis::Predicate p(symbol, {{"dead"}, {"live", true, true, true}}, tapis::PredicateKind::summary);
    p.set_parameter_buckets({tapis::index_bucket, tapis::mixed_bucket(1)});
    auto x = context.Int.constant("x");
    auto y = context.Int.constant("y");
    auto inner = context.Int.constant("x");
    auto zero = context.Int.value("0")->expr();
    auto atom = p.apply({y, x});
    auto guard = context.exists({inner}, context.And(context.eq(inner, zero), context.lt(x, inner)));
    tapis::Assertion query(tapis::CHCClause{{x, y}, guard, {atom}, context.Bool.False()});
    tapis::ProblemPipeline pipeline(tapis::Problem(context, {p}, {query}, {{atom, {true, false}}}));
    pipeline.transform(std::make_unique<pp::PredicateArgumentSlicing>());
    const auto &problem = pipeline.problem();
    const auto &reduced = problem.predicates().front();
    const auto &clause = *problem.assertions().front().chc();
    check(reduced.name() == p.name() && reduced.kind() == p.kind() && reduced.parameters().size() == 1,
          "Quantified guard lost its free variable or blocked slicing");
    const auto &info = reduced.parameter_info(0);
    check(info.name == "live" && info.is_shadow && info.is_data && info.is_unsigned &&
                  !problem.is_unsigned_argument(clause.body.front(), 0),
          "Dropped source metadata while projecting");
    check(clause.variables.size() == 1 && clause.variables[0] == x && clause.guard == guard &&
                  reduced.parameter_buckets()[0] == tapis::mixed_bucket(0),
          "Incorrect binder or private bucket");
    auto solution = context.ge(reduced.parameters()[0], zero);
    check(pipeline.lift({{reduced.symbol(), solution}}).at(symbol)->sy_equals(context.ge(p.parameters()[1], zero)),
          "Slice reconstruction selected the wrong source argument");
    check_lift(pipeline, {{reduced.symbol(), solution}});
  }

  void check_joins() {
    tf::Context context;
    auto integer = context.Int.sort();
    auto boolean = context.Bool.sort();
    auto x = context.Int.constant("x"), y = context.Int.constant("y");
    auto yes = context.Bool.True(), no = context.Bool.False();
    tapis::Predicate p(context.UF.constant("P", {integer, integer}, boolean));
    tapis::Predicate q(context.UF.constant("Q", {integer}, boolean));
    tapis::Predicate r(context.UF.constant("R", {integer}, boolean));
    std::vector<tapis::Assertion> assertions;
    assertions.emplace_back(tapis::CHCClause{{x, y}, yes, {p.apply({x, y}), q.apply({x})}, no});
    assertions.emplace_back(tapis::CHCClause{{x}, yes, {p.apply({x, x})}, no});
    assertions.emplace_back(tapis::CHCClause{{x}, yes, {r.apply({x})}, no});
    tapis::ProblemPipeline pipeline(tapis::Problem(context, {p, q, r}, std::move(assertions)));
    pipeline.transform(std::make_unique<pp::PredicateArgumentSlicing>());
    const auto &predicates = pipeline.problem().predicates();
    check(predicates[0].parameters() == p.parameters() && predicates[1].symbol() == q.symbol(),
          "Lost the join within or across premises");
    check(predicates[2].parameters().empty() && predicates[2].symbol()->sort()->is_bool(),
          "Failed to project an unused argument to a nullary predicate");
    check_lift(pipeline, {{p.symbol(), no}, {q.symbol(), no}, {predicates[2].symbol(), no}});
  }

  void check_boolean_slicing() {
    tf::Context context;
    auto boolean = context.Bool.sort();
    auto yes = context.Bool.True(), no = context.Bool.False();
    auto x = context.Bool.constant("x"), y = context.Bool.constant("y"), z = context.Bool.constant("z");
    tapis::Predicate p(context.UF.constant("P", {boolean, boolean}, boolean));
    auto state = p.apply({x, y});
    std::vector<tapis::Assertion> clauses;
    clauses.emplace_back(tapis::CHCClause{{y}, yes, {}, p.apply({yes, y})});
    clauses.emplace_back(tapis::CHCClause{{x, y, z}, context.eq(z, context.Not(y)), {state}, p.apply({x, z})});
    clauses.emplace_back(tapis::CHCClause{{x, y}, context.Not(x), {state}, no});
    tapis::ProblemPipeline pipeline(tapis::Problem(context, {p}, std::move(clauses)));
    pipeline.transform(std::make_unique<pp::PredicateArgumentSlicing>());
    const auto &reduced = pipeline.problem().predicates().front();
    check(reduced.parameters().size() == 1, "A local Boolean gate kept an unobserved state coordinate");
    check_lift(pipeline, {{reduced.symbol(), reduced.parameters()[0]}});
  }

  void check_merging() {
    tf::Context context;
    auto integer = context.Int.sort(), boolean = context.Bool.sort();
    auto symbol = context.UF.constant("P", {integer, integer, boolean, boolean, boolean}, boolean);
    tapis::Predicate p(symbol, {{"x", true}, {"y"}, {"a"}, {"b"}, {"c"}}, tapis::PredicateKind::invariant);
    p.set_parameter_buckets({tapis::index_bucket, tapis::data_bucket, tapis::ordinary_bucket, tapis::ordinary_bucket,
                             tapis::ordinary_bucket});
    const auto &args = p.parameters();
    auto equality = context.eq(args[0], args[1]);
    auto complement = context.eq(args[2], context.Not(args[3]));
    auto invariant = context.And({equality, complement, args[4]});
    auto yes = context.Bool.True(), no = context.Bool.False();
    auto zero = context.Int.value("0")->expr(), one = context.Int.value("1")->expr();
    auto x = context.Int.constant("x"), y = context.Int.constant("y");
    auto a = context.Bool.constant("a");
    auto head = p.apply({x, y, a, context.Not(a), yes});
    std::vector<tapis::Assertion> clauses;
    clauses.emplace_back(tapis::CHCClause{{x, y, a}, context.eq(x, y), {}, head});
    clauses.emplace_back(tapis::CHCClause{{}, yes, {p.apply({zero, one, yes, no, yes})}, no});
    clauses.emplace_back(tapis::CHCClause{{}, yes, {p.apply({zero, zero, yes, yes, yes})}, no});
    clauses.emplace_back(tapis::CHCClause{{}, yes, {p.apply({zero, zero, yes, no, no})}, no});
    tapis::Problem source(context, {p}, std::move(clauses), {{head, {false, true, false, false, false}}});
    source.set_preanalysis({{{symbol, invariant}}, true, false, false});
    pp::PredicateArgumentMerging merge;
    check(merge.transform(source).predicates()[0].symbol() == symbol, "Merged an uncertified equality");
    source.set_preanalysis({{{symbol, invariant}}, true, true, false});
    check(merge.transform(source).predicates()[0].symbol() == symbol, "Merged before strengthening");
    tapis::ProblemPipeline pipeline(std::move(source));
    pipeline.transform(std::make_unique<pp::InvariantStrengthening>());
    pipeline.transform(std::make_unique<pp::PredicateArgumentMerging>());
    const auto &problem = pipeline.problem();
    const auto &reduced = problem.predicates()[0];
    const auto &fact = *problem.assertions()[0].chc();
    check(reduced.parameters().size() == 2 && reduced.parameter_info(1).name == "a" &&
                  reduced.parameter_buckets()[0] == tapis::mixed_bucket(0),
          "Incorrect equality representatives");
    check(reduced.kind() == p.kind() && !problem.is_unsigned_argument(fact.head, 0) && fact.variables.size() == 2,
          "Incorrect metadata or clause-local substitution after merging");
    check(problem.preanalysis()->strengthened && problem.preanalysis()->invariants.contains(reduced.symbol()),
          "Missing reduced invariant");
    check_lift(pipeline, {{reduced.symbol(), yes}});
  }

  void check_shared_lengths() {
    tf::Context context;
    auto array = context.SizedArray.sort(context.Int.sort());
    tapis::Predicate p(context.UF.constant("P", {array, array, context.Int.sort()}, context.Bool.sort()));
    const auto &args = p.parameters();
    auto invariant = context.And(context.eq(p.length(0), args[2]), context.eq(p.length(1), args[2]));
    tapis::Problem problem(context, {p}, {});
    problem.set_preanalysis({{{p.symbol(), invariant}}, true, true, true});
    auto result = pp::PredicateArgumentMerging().transform(problem);
    check(result.predicates()[0].parameters() == args, "Shared lengths merged two distinct arrays");
  }

  void check_factoring() {
    tf::Context context;
    auto integer = context.Int.sort(), boolean = context.Bool.sort();
    auto zero = context.Int.value("0")->expr();
    auto n = context.Int.constant("n"), x = context.Int.constant("x");
    auto yes = context.Bool.True(), no = context.Bool.False();
    tapis::Predicate p(context.UF.constant("P", {integer, integer}, boolean), {{"n", true}, {"x"}});
    tapis::Predicate q(context.UF.constant("Q", {integer, integer}, boolean), {{"x"}, {"n"}});
    auto entry = p.apply({n, x});
    auto next = q.apply({context.add(x, n), n});
    std::vector<tapis::Assertion> clauses;
    clauses.emplace_back(tapis::CHCClause{{n, x}, context.ge(n, zero), {}, entry});
    clauses.emplace_back(tapis::CHCClause{{n, x}, context.ge(n, zero), {}, q.apply({x, n})});
    clauses.emplace_back(tapis::CHCClause{{n, x}, yes, {entry}, next});
    clauses.emplace_back(tapis::CHCClause{{n, x}, context.lt(n, zero), {q.apply({x, n})}, no});
    tapis::ProblemPipeline pipeline(tapis::Problem(context, {p, q}, std::move(clauses)));
    pipeline.transform(std::make_unique<pp::SharedPredicateFactoring>());
    const auto &problem = pipeline.problem();
    check(problem.predicates().size() == 3 && problem.assertions().size() == 6,
          "Expected one common predicate and a shared obligation at each entry");
    const auto &shared = problem.predicates().back();
    check(shared.parameters().size() == 1 && problem.assertions()[4].chc()->body.size() == 2,
          "Factoring dropped the residual or missed a permuted tuple");
    check(problem.is_unsigned_argument(problem.assertions().front().chc()->head, 0) &&
                  !problem.is_unsigned_argument(problem.assertions()[2].chc()->head, 0),
          "Lost shared actual signedness");
    auto condition = context.ge(shared.parameters()[0], zero);
    check_lift(pipeline, {{shared.symbol(), condition}, {p.symbol(), yes}, {q.symbol(), yes}});

    // Independent coordinates from different premises cannot carry a joint property.
    auto a = context.Int.constant("a"), b = context.Int.constant("b");
    tapis::Assertion split(tapis::CHCClause{{n, x, a, b}, yes, {p.apply({n, a}), p.apply({b, x})}, q.apply({n, x})});
    tapis::Problem nonlinear(context, {p, q}, {split});
    check(tapis::analysis::stable_parameters(nonlinear).empty(), "Combined a tuple across unrelated premises");
  }

  void check_array_factoring() {
    tf::Context context;
    auto integer = context.Int.sort(), array = context.SizedArray.sort(integer);
    auto x = context.constant("x", array), y = context.constant("y", array);
    auto n = context.Int.constant("n"), k = context.Int.constant("k");
    auto zero = context.Int.value("0")->expr();
    auto nonnegative = [&](const tf::Expr &a, const tf::Expr &bound) {
      auto range = context.And(context.le(zero, k), context.lt(k, bound));
      auto element = context.SizedArray.select(a, k, zero);
      return context.forall({k}, context.implies(range, context.ge(element, zero)));
    };
    tapis::Predicate p(context.UF.constant("P", {integer, array}, context.Bool.sort()), {{"n"}, {"a"}});
    tapis::Predicate q(context.UF.constant("Q", {array, integer}, context.Bool.sort()), {{"b"}, {"n"}});
    auto entry = p.apply({n, x}), exit = q.apply({y, n});
    std::vector<tapis::Assertion> clauses;
    clauses.emplace_back(tapis::CHCClause{{n, x}, nonnegative(x, n), {}, entry});
    clauses.emplace_back(tapis::CHCClause{{n, x, y}, context.eq(x, y), {entry}, exit});
    clauses.emplace_back(tapis::CHCClause{{n, y}, context.Not(nonnegative(y, n)), {exit}, context.Bool.False()});
    tapis::ProblemPipeline pipeline(tapis::Problem(context, {p, q}, std::move(clauses)));
    pipeline.transform(std::make_unique<pp::SharedPredicateFactoring>());
    const auto &shared = pipeline.problem().predicates().back();
    check(shared.parameters().size() == 2 && shared.length(1), "Lost the stable array or its bound");
    auto property = nonnegative(shared.parameters()[1], shared.parameters()[0]);
    check_lift(pipeline,
               {{shared.symbol(), property}, {p.symbol(), context.Bool.True()}, {q.symbol(), context.Bool.True()}});
  }

} // namespace

int main() {
  check_validation_scope();
  check_slicing();
  check_joins();
  check_boolean_slicing();
  check_merging();
  check_shared_lengths();
  check_factoring();
  check_array_factoring();
}
