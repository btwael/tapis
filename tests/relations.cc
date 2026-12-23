//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include <stdexcept>
#include "tapis/analysis/boolean_correspondence.hh"
#include "tapis/preprocessing/acyclic_predicate_elimination.hh"
#include "tapis/preprocessing/boolean_relations.hh"
#include "termface/z3.hh"

namespace {

  namespace tf = termface::core;

  void check(bool result, const char *description) {
    if(!result) throw std::runtime_error(description);
  }

  void equivalent(const tf::Expr &actual, const tf::Expr &expected, const char *description) {
    auto &context = actual->context();
    termface::Z3Solver solver(context);
    solver.add(context.distinct(actual, expected));
    check(solver.check() == tf::CheckResult::unsat, description);
  }

  void check_elimination() {
    tf::Context context;
    auto integer = context.Int.sort();
    auto boolean = context.Bool.sort();
    tapis::Predicate p(context.UF.constant("p", {integer, integer}, boolean), {{"x"}, {"y"}});
    tapis::Predicate q(context.UF.constant("q", {integer}, boolean));
    tapis::Predicate r(context.UF.constant("r", {integer}, boolean), {{"n", true}});
    tapis::Predicate done(context.Bool.constant("done"));
    auto x = context.Int.constant("x@0");
    auto zero = context.Int.value("0")->expr(), one = context.Int.value("1")->expr();
    auto yes = context.Bool.True(), no = context.Bool.False();
    auto recursive = r.apply({x});

    std::vector<tapis::Assertion> clauses;
    auto witness = p.parameters()[0];
    clauses.emplace_back(tapis::CHCClause{{witness}, yes, {}, p.apply({witness, witness})});
    clauses.emplace_back(tapis::CHCClause{{x}, yes, {p.apply({x, zero}), p.apply({x, x})}, q.apply({x})});
    clauses.emplace_back(tapis::CHCClause{{}, yes, {q.apply({zero})}, done.symbol()});
    clauses.emplace_back(tapis::CHCClause{{x}, yes, {recursive, q.apply({x})}, r.apply({x})});
    clauses.emplace_back(tapis::CHCClause{{}, yes, {done.symbol(), q.apply({one})}, no});
    tapis::Problem problem(context, {p, q, r, done}, std::move(clauses), {{recursive, {false}}});
    problem.set_preanalysis(
            {{{p.symbol(), yes}, {q.symbol(), yes}, {r.symbol(), yes}, {done.symbol(), yes}}, true, true, true});

    tapis::preprocessing::AcyclicPredicateElimination pass;
    auto reduced = pass.transform(problem);
    check(reduced.predicates().size() == 1 && reduced.find_predicate(r.symbol()) && reduced.assertions().size() == 2,
          "Recursive predicate or query was removed");
    const auto &rule = *reduced.assertions()[0].chc();
    check(rule.body.size() == 1 && !reduced.is_unsigned_argument(rule.body[0], 0), "Lost actual signedness");
    check(reduced.preanalysis()->strengthened && reduced.preanalysis()->invariants.size() == 1 &&
                  reduced.preanalysis()->invariants.contains(r.symbol()),
          "Stale analysis after elimination");
    equivalent(rule.guard, context.eq(x, zero), "Incorrect inlined rule");
    equivalent(reduced.assertions()[1].chc()->guard, no, "Incorrect inlined query");

    auto solution = pass.lift({{r.symbol(), no}});
    check(solution.size() == 4 && solution.at(r.symbol()) == no, "Lost surviving interpretation");
    equivalent(solution.at(p.symbol()), context.eq(p.parameters()[0], p.parameters()[1]),
               "Lost repeated head argument");
    equivalent(solution.at(q.symbol()), context.eq(q.parameters()[0], zero), "Lost a repeated premise");
    equivalent(solution.at(done.symbol()), yes, "Incorrect nullary definition");
  }

  void check_projection() {
    tf::Context context;
    auto integer = context.Int.sort();
    auto boolean = context.Bool.sort();
    auto yes = context.Bool.True();
    auto zero = context.Int.value("0")->expr(), two = context.Int.value("2")->expr();
    auto x = context.Int.constant("x");
    auto a = context.SizedArray.constant("a", integer);
    tapis::Predicate even(context.UF.constant("even", {integer}, boolean));
    tapis::Predicate blocked(context.UF.constant("blocked", {integer}, boolean));
    tapis::Predicate dependent(context.Bool.constant("dependent"));
    std::vector<tapis::Assertion> clauses;
    clauses.emplace_back(tapis::CHCClause{{x}, context.ge(x, zero), {}, even.apply({context.mul(two, x)})});
    clauses.emplace_back(tapis::CHCClause{{}, yes, {}, blocked.apply({zero})});
    clauses.emplace_back(tapis::CHCClause{{a}, context.gt(context.SizedArray.size(a), zero), {}, blocked.apply({two})});
    clauses.emplace_back(tapis::CHCClause{{}, yes, {blocked.apply({two})}, dependent.symbol()});
    tapis::Problem problem(context, {even, blocked, dependent}, std::move(clauses));

    tapis::preprocessing::AcyclicPredicateElimination pass;
    auto reduced = pass.transform(problem);
    check(reduced.predicates().size() == 2 && reduced.find_predicate(blocked.symbol()) &&
                  reduced.find_predicate(dependent.symbol()) && reduced.assertions().size() == 3,
          "A failed array projection must retain every case and its dependents");
    auto expected = context.exists(
            {x}, context.And(context.ge(x, zero), context.eq(even.parameters()[0], context.mul(two, x))));
    equivalent(pass.lift({}).at(even.symbol()), expected, "Integer projection lost an input constraint");
  }

  void check_correspondence() {
    tf::Context context;
    auto boolean = context.Bool.sort();
    auto yes = context.Bool.True(), no = context.Bool.False();
    auto x = context.Bool.constant("x"), y = context.Bool.constant("y"), z = context.Bool.constant("z");
    tapis::Predicate p(context.UF.constant("p", {boolean, boolean, boolean}, boolean));
    tapis::Predicate q(context.UF.constant("q", {boolean}, boolean));
    auto atom = p.apply({x, y, z});
    std::vector<tapis::Assertion> clauses;
    // The first rule must be reconsidered when the recursive rule weakens p.
    clauses.emplace_back(tapis::CHCClause{{x, y, z}, yes, {atom, atom}, q.apply({x})});
    clauses.emplace_back(tapis::CHCClause{{}, yes, {}, p.apply({yes, no, yes})});
    clauses.emplace_back(tapis::CHCClause{{x, y, z}, yes, {atom}, p.apply({y, x, z})});
    tapis::Problem problem(context, {p, q}, std::move(clauses));
    tapis::analysis::BooleanCorrespondence().run(problem);
    check(problem.preanalysis() && problem.preanalysis()->certified && !problem.preanalysis()->strengthened,
          "Missing certified Boolean correspondences");
    const auto &invariants = problem.preanalysis()->invariants;
    const auto &args = p.parameters();
    equivalent(invariants.at(p.symbol()), context.And(context.Xor(args[0], args[1]), args[2]),
               "Lost a complement or constant");
    equivalent(invariants.at(q.symbol()), yes, "Published a stale Boolean invariant");
  }

  void check_relations() {
    tf::Context context;
    auto boolean = context.Bool.sort();
    auto x = context.Int.constant("x"), zero = context.Int.value("0")->expr();
    auto b = context.Bool.constant("b"), c = context.Bool.constant("c"), dead = context.Bool.constant("dead");
    tapis::Predicate p(context.UF.constant("p", {boolean, context.Int.sort()}, boolean), {{"b"}, {"x", true}});
    auto head = p.apply({b, x});
    auto guard = context.And(
            {context.eq(b, context.Not(c)), context.eq(c, context.lt(x, zero)), context.eq(dead, context.Or(b, c))});
    auto cycle = context.And(context.eq(b, c), context.eq(c, context.Not(b)));
    std::vector<tapis::Assertion> clauses;
    clauses.emplace_back(tapis::CHCClause{{b, c, dead, x}, guard, {}, head});
    clauses.emplace_back(tapis::CHCClause{{b, c}, cycle, {}, context.Bool.False()});
    tapis::Problem problem(context, {p}, std::move(clauses), {{head, {false, false}}});
    problem.set_preanalysis({{{p.symbol(), context.Bool.True()}}, true, true, true});

    tapis::preprocessing::BooleanRelations pass;
    auto reduced = pass.transform(problem);
    const auto &fact = *reduced.assertions()[0].chc();
    check(fact.variables.size() < 4 && !reduced.is_unsigned_argument(fact.head, 1), "Lost the Boolean interface");
    auto flag = tapis::arguments_of(fact.head).at(0);
    auto output = context.Bool.constant("output");
    auto actual = context.exists(fact.variables,
                                 context.And({fact.guard, context.eq(output, flag), context.eq(x, p.parameters()[1])}));
    equivalent(actual, context.eq(output, context.ge(p.parameters()[1], zero)), "Lost a theory dependency");
    equivalent(reduced.assertions()[1].chc()->guard, context.Bool.False(), "Dropped a cyclic Boolean constraint");
    check(reduced.preanalysis()->strengthened && pass.lift(reduced.preanalysis()->invariants).contains(p.symbol()),
          "Boolean projection dropped predicate metadata");
  }

} // namespace

int main() {
  check_elimination();
  check_projection();
  check_correspondence();
  check_relations();
}
