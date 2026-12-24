//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include <cfenv>
#include <stdexcept>
#include "tapis/analysis/absint/domains/apron.hh"
#include "tapis/analysis/absint/interpreter.hh"
#include "tapis/analysis/absint/invariants.hh"
#include "termface/solvers/z3/solver.hh"

namespace {

  namespace tf = termface::core;
  namespace ai = tapis::analysis::absint;
  using Domain = tapis::AbsIntDomain;
  using Solver = termface::solvers::z3::Solver;

  void check(bool result, const char *description) {
    if(!result) throw std::runtime_error(description);
  }

  void equivalent(const tf::Expr &actual, const tf::Expr &expected) {
    Solver solver(actual->context());
    solver.add(actual->context().distinct(actual, expected));
    if(solver.check() != tf::CheckResult::unsat) {
      throw std::runtime_error("Expected " + actual->context().to_string(expected) + ", got " +
                               actual->context().to_string(actual));
    }
  }

  void check_boolean_relations() {
    tf::Context context;
    auto b = context.Bool.sort();
    auto symbol = context.UF.constant("P", {b, b, b}, b);
    tapis::Predicate p(symbol);
    auto x = context.Bool.constant("x");
    auto y = context.Bool.constant("y");
    auto yes = context.Bool.True();
    auto no = context.Bool.False();
    tapis::Assertion fact(tapis::CHCClause{{}, yes, {}, p.apply({yes, no, yes})});
    tapis::Assertion swap(tapis::CHCClause{{x, y}, yes, {p.apply({x, y, yes})}, p.apply({y, x, yes})});
    tapis::Problem problem(context, {p}, {fact, swap});
    const auto &args = p.parameters();
    auto expected = context.And(context.eq(args[0], context.Not(args[1])), args[2]);
    ai::AbstractInterpreter(Domain::Bool).run(problem);
    const auto &result = *problem.preanalysis();
    check(result.certified && result.converged, "Boolean fixpoint failed");
    equivalent(result.invariants.at(symbol), expected);
  }

  void check_product() {
    tf::Context context;
    auto i = context.Int.sort();
    auto b = context.Bool.sort();
    auto symbol = context.UF.constant("P", {i, b, i}, b);
    tapis::Predicate p(symbol);
    p.set_parameter_buckets({tapis::index_bucket, tapis::ordinary_bucket, tapis::data_bucket});
    auto big = context.Int.value("9007199254740992")->expr();
    auto x = context.Int.constant("x");
    auto yes = context.Bool.True();
    auto ready = context.Bool.constant("ready");
    tapis::Assertion fact(tapis::CHCClause{{}, yes, {}, ready});
    tapis::Assertion step(tapis::CHCClause{{x}, context.eq(x, big), {ready, ready}, p.apply({x, yes, x})});
    for(auto domain: {Domain::Box, Domain::Octagon, Domain::Polka}) {
      tapis::Problem problem(context, {p, tapis::Predicate(ready)}, {fact, step});
      ai::AbstractInterpreter(domain).run(problem);
      const auto &result = *problem.preanalysis();
      check(result.certified && result.converged, "Numerical product failed");
      equivalent(result.invariants.at(symbol), context.And(context.eq(p.parameters()[0], big), p.parameters()[1]));
      equivalent(result.invariants.at(ready), yes);
    }
  }

  void check_outward_rounding() {
    tf::Context context;
    auto x = context.Int.constant("x");
    auto symbol = context.UF.constant("Rounded", {x->sort()}, context.Bool.sort());
    tapis::Predicate p(symbol);
    auto arg = p.parameters().front();
    // The integer 2^53 + 1 lies exactly between adjacent doubles.
    auto big = context.Int.value("9007199254740993")->expr();
    auto one = context.Int.value("1")->expr();
    for(auto value: {big, context.neg(big)}) {
      tapis::Assertion fact(tapis::CHCClause{{x}, context.eq(x, value), {}, p.apply({x})});
      for(auto domain: {Domain::Box, Domain::Octagon, Domain::Polka}) {
        tapis::Problem problem(context, {p}, {fact});
        auto rounding = std::fegetround();
        ai::AbstractInterpreter(domain).run(problem);
        check(std::fegetround() == rounding, "Abstract interpretation changed the caller's rounding mode");
        const auto &result = *problem.preanalysis();
        Solver solver(context);
        check(ai::is_inductive(problem, result.invariants, solver), "A rounded bound excluded the source integer");
        auto expected = domain == Domain::Polka ? context.eq(arg, value)
                                                : context.And(context.ge(arg, context.sub(value, one)),
                                                              context.le(arg, context.add(value, one)));
        equivalent(result.invariants.at(symbol), expected);
      }
    }
  }

  void check_octagon_projection() {
    tf::Context context;
    ai::ApronDomain octagon(ai::ApronDomain::Kind::oct, context);
    auto x = context.Int.constant("x"), y = context.Int.constant("y");
    // Eliminating y from x <= y and x + y <= c gives 2x <= c.
    for(auto bound: {"3", "-3"}) {
      auto c = context.Int.value(bound)->expr();
      auto guard = context.And(context.le(x, y), context.le(context.add(x, y), c));
      auto state = octagon.abstract_formula(guard, {x, y});
      auto projection = octagon.project(*state, {x});
      equivalent(octagon.to_formula(*projection).formula, context.le(context.add(x, x), c));
    }
  }

  void check_lengths() {
    tf::Context context;
    auto a = context.SizedArray.constant("a", context.Int.sort());
    auto b = context.SizedArray.constant("b", context.Int.sort());
    auto x = context.Int.constant("x");
    auto zero = context.Int.value("0")->expr();
    auto symbol = context.UF.constant("P", {a->sort(), b->sort(), x->sort()}, context.Bool.sort());
    tapis::Predicate p(symbol);
    auto update = context.SizedArray.store(a, zero, x);
    auto guard = context.And({context.eq(context.SizedArray.size(a), x), context.eq(b, update),
                              context.forall({x}, context.ge(context.SizedArray.select(a, x, zero), zero))});
    tapis::Assertion fact(tapis::CHCClause{{a, b, x}, guard, {}, p.apply({a, b, x})});
    tapis::Problem problem(context, {p}, {fact});
    ai::AbstractInterpreter(Domain::Octagon).run(problem);
    auto n = p.parameters()[2];
    auto expected = context.And({context.eq(p.length(0), n), context.eq(p.length(1), n), context.ge(n, zero)});
    equivalent(problem.preanalysis()->invariants.at(symbol), expected);
  }

  void check_iteration_limit() {
    tf::Context context;
    auto symbol = context.UF.constant("P", {context.Int.sort()}, context.Bool.sort());
    tapis::Predicate p(symbol);
    auto zero = context.Int.value("0")->expr();
    auto one = context.Int.value("1")->expr();
    auto x = context.Int.constant("x");
    auto yes = context.Bool.True();
    tapis::Assertion fact(tapis::CHCClause{{}, yes, {}, p.apply({zero})});
    tapis::Assertion step(tapis::CHCClause{{x}, yes, {p.apply({x})}, p.apply({context.add(x, one)})});
    tapis::Assertion query(tapis::CHCClause{{x}, yes, {p.apply({x})}, context.Bool.False()});
    tapis::Problem problem(context, {p}, {fact, step, query});
    auto known = context.ge(p.parameters().front(), zero);
    problem.set_preanalysis({{{symbol, known}}, false, true, false});
    auto &limit = tapis::get_options().absint.iterations;
    auto previous = limit;
    limit = 1;
    ai::AbstractInterpreter(Domain::Octagon).run(problem);
    limit = previous;
    const auto &result = *problem.preanalysis();
    check(!result.converged && result.certified, "Unfinished snapshot must be filtered");
    equivalent(result.invariants.at(symbol), known);
    Solver solver(context);
    check(ai::is_inductive(problem, result.invariants, solver), "Kept a non-inductive candidate");
  }

  void check_candidate_dependencies() {
    tf::Context context;
    auto p = context.Bool.constant("P");
    auto q = context.Bool.constant("Q");
    auto yes = context.Bool.True();
    auto no = context.Bool.False();
    tapis::Assertion step(tapis::CHCClause{{}, yes, {p}, q});
    tapis::Assertion fact(tapis::CHCClause{{}, yes, {}, p});
    tapis::Problem problem(context, {tapis::Predicate(p), tapis::Predicate(q)}, {step, fact});
    Solver solver(context);
    auto result = ai::filter_candidates(problem, {{p, no}, {q, no}}, {}, solver);
    // Q = false is supported during the first round, before P = false is rejected.
    equivalent(result.at(p), yes);
    equivalent(result.at(q), yes);
  }

  class UnknownSolver: public Solver {
  public:
    using Solver::Solver;

    tf::CheckResult check() override { return tf::CheckResult::unknown; }
  };

  void check_filtering() {
    tf::Context context;
    auto symbol = context.UF.constant("P", {context.Int.sort()}, context.Bool.sort());
    tapis::Predicate p(symbol);
    auto zero = context.Int.value("0")->expr();
    auto x = p.parameters()[0];
    auto lower = context.ge(x, zero);
    auto upper = context.le(x, zero);
    auto local = context.Int.constant("local");
    tapis::Assertion fact(tapis::CHCClause{{}, context.Bool.True(), {}, p.apply({zero})});
    tapis::Problem problem(context, {p}, {fact});

    // Drop an unscoped conjunct without losing its independent sibling.
    Solver solver(context);
    auto invalid = context.eq(local, zero);
    auto result = ai::filter_candidates(problem, {{symbol, context.And(lower, invalid)}}, {}, solver);
    equivalent(result.at(symbol), lower);

    // Failure to prove the new upper bound leaves the known lower bound intact.
    UnknownSolver unknown(context);
    result = ai::filter_candidates(problem, {{symbol, upper}}, {{symbol, lower}}, unknown);
    equivalent(result.at(symbol), lower);
  }

  void check_weakening() {
    tf::Context context;
    auto a = context.SizedArray.constant("a", context.Int.sort());
    auto b = context.SizedArray.constant("b", context.Int.sort());
    auto zero = context.Int.value("0")->expr();
    auto x = context.Int.constant("x");
    auto symbol = context.UF.constant("P", {a->sort(), b->sort(), x->sort()}, context.Bool.sort());
    tapis::Predicate p(symbol);
    auto read = context.eq(context.SizedArray.select(a, x, zero), zero);
    auto guard = context.And(context.distinct(a, b), context.Not(context.And(read, context.ge(x, zero))));
    tapis::Assertion fact(tapis::CHCClause{{a, b, x}, guard, {}, p.apply({a, b, x})});
    tapis::Problem problem(context, {p}, {fact});
    ai::AbstractInterpreter(Domain::Octagon).run(problem);
    auto invariant = problem.preanalysis()->invariants.at(symbol);
    // The unsupported read may be false. Array disequality also permits equal lengths.
    Solver solver(context);
    solver.add(invariant);
    solver.add(context.eq(p.parameters()[2], zero));
    solver.add(context.eq(p.length(0), p.length(1)));
    check(solver.check() == tf::CheckResult::sat, "Unsound weakening under negation or array disequality");
  }

} // namespace

int main() {
  check_boolean_relations();
  check_product();
  check_outward_rounding();
  check_octagon_projection();
  check_lengths();
  check_iteration_limit();
  check_candidate_dependencies();
  check_filtering();
  check_weakening();
}
