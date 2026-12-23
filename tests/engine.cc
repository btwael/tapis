//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include <algorithm>
#include <stdexcept>
#include <string>
#include <vector>
#include "termface/solvers/z3/solver.hh"
#include "tapis/engines/ai/ai.hh"
#include "tapis/engines/hornice/qdt/diagramization/array_elimination.hh"
#include "tapis/engines/hornice/qdt/diagramization/equality.hh"
#include "tapis/engines/hornice/qdt/diagramization/universal.hh"
#include "tapis/engines/hornice/teacher.hh"

namespace {

  namespace tf = termface::core;
  namespace ice = tapis::HornICE;

  void check(bool result, const char *description) {
    if(!result) {
      throw std::runtime_error(description);
    }
  }

  void check_analysis() {
    tf::Context context;
    auto integer = context.Int.sort();
    auto symbol = context.UF.constant("P", std::vector<tf::Sort>(12, integer), context.Bool.sort());
    tapis::Predicate p(symbol);
    std::vector<tapis::BucketId> buckets(12, tapis::index_bucket);
    buckets.back() = tapis::data_bucket;
    p.set_parameter_buckets(buckets);

    // Repeated arguments, a shared data argument and more than ten dimensions
    // exercise projection independently of the order of APRON variable names.
    auto atom = [&](tf::Expr x, tf::Expr y) {
      std::vector<tf::Expr> args{x, y};
      for(int i = 2; i <= 10; ++i) {
        args.push_back(context.Int.value(std::to_string(i))->expr());
      }
      args.push_back(x);
      return p.apply(args);
    };
    auto x = context.Int.constant("x");
    auto y = context.Int.constant("y");
    auto zero = context.Int.value("0")->expr();
    auto one = context.Int.value("1")->expr();
    auto guard = context.Not(context.lt(x, zero));
    tapis::Assertion fact(tapis::CHCClause{{x}, guard, {}, atom(x, x)});
    auto next = atom(context.add(x, one), context.add(y, one));
    tapis::Assertion step(tapis::CHCClause{{x, y}, context.Bool.True(), {atom(x, y)}, next});
    tapis::Problem problem(context, {p}, {fact, step});
    const auto &predicate = problem.predicates().front();
    const auto &args = predicate.parameters();

    using Domain = tapis::AbsIntDomain;
    for(auto domain: {Domain::Box, Domain::Octagon, Domain::Polka}) {
      tapis::ai::AbstractInterpreter(domain).run(problem);
      auto invariant = problem.preanalysis()->invariants.at(predicate.symbol());
      check(problem.preanalysis()->converged, "Preanalysis failed to converge");
      for(const auto &variable: context.free_variables(invariant)) {
        check(std::find(args.begin(), args.end() - 1, variable) != args.end() - 1,
              "Kept a clause local or untracked data parameter");
      }
      termface::solvers::z3::Solver solver(context);
      solver.add(invariant);
      check(solver.check() == tf::CheckResult::sat, "Excluded every reachable state");
      auto expected = context.eq(args[10], context.Int.value("10")->expr());
      if(domain != Domain::Box) {
        expected = context.And({expected, context.eq(args[0], args[1]), context.ge(args[0], zero)});
      }
      solver.add(context.Not(expected));
      check(solver.check() == tf::CheckResult::unsat, "Lost a bound or misidentified a formal parameter");
    }
  }

  void check_shared_length() {
    namespace qdt = ice::qdt;
    tf::Context context;
    auto integer = context.Int.sort();
    auto array = context.Array.sort(integer, integer);
    auto symbol = context.UF.constant("Arrays", {array, integer, array, integer, integer}, context.Bool.sort());
    std::vector<tapis::ParameterInfo> info(5);
    info[0].name = "a";
    info[0].size_parameter = 1;
    info[1].name = ".a!size";
    info[1].is_shadow = true;
    info[2].name = "b";
    info[2].size_parameter = 3;
    info[3].name = ".b!size";
    info[3].is_shadow = true;
    info[4].name = "N";
    tapis::Predicate arrays(symbol, info);
    auto a = context.constant("a", array);
    auto b = context.constant("b", array);
    auto n = context.Int.constant("N");
    auto atom = arrays.apply({a, n, b, n, n});
    tapis::Assertion fact(tapis::CHCClause{{a, b, n}, context.Bool.True(), {}, atom});
    tapis::ProblemPipeline pipeline(tapis::Problem(context, {arrays}, {fact}));
    pipeline.analyze(tapis::ai::AbstractInterpreter(tapis::AbsIntDomain::Octagon));
    const auto &problem = pipeline.problem();
    const auto &predicate = problem.predicate_of(atom);
    const auto &args = predicate.parameters();

    z3::context z3_context;
    qdt::QuantifierManager manager(problem, 1);
    qdt::DiagramPipeline diagrams(z3_context);
    diagrams.add(std::make_unique<qdt::UniversalDiagramization>(manager, true));
    diagrams.add(std::make_unique<qdt::ArrayEliminationDiagramization>());
    diagrams.add(std::make_unique<qdt::EqualityDiagramization>(problem, problem.preanalysis()->invariants));
    auto view = diagrams.project_views(problem).at(&predicate);
    check(view.aliases.size() == 2 && view.aliases.at(args[1]) == args[4] && view.aliases.at(args[3]) == args[4],
          "Did not project both synthetic lengths onto N");
    const auto &indices = manager.quantifiers(&predicate);
    check(view.dimensions.size() == 5 && indices.size() == 2 && indices[0]->array != indices[1]->array,
          "Sharing a length merged independent array reads");

    // Both orders of the two indices must be possible, even when the lengths agree.
    auto ordered = context.le(indices[0]->quantifier, indices[1]->quantifier);
    termface::solvers::z3::Solver solver(context);
    solver.add(problem.preanalysis()->invariants.at(symbol));
    solver.add(context.eq(args[4], context.Int.value("2")->expr()));
    solver.add(context.Not(manager.quantify(&predicate, ordered)));
    check(solver.check() == tf::CheckResult::sat, "Imposed an ordering across distinct arrays");
  }

  void check_teacher() {
    tf::Context context;
    auto integer = context.Int.sort();
    auto zero = context.Int.value("0")->expr();
    auto one = context.Int.value("1")->expr();
    auto a = context.Array.constant("a", integer, integer);
    auto n = context.Int.constant("n");
    auto ready = context.Bool.constant("ready");
    std::vector<tapis::ParameterInfo> info(2);
    info[0].size_parameter = 1;
    tapis::Predicate p(context.UF.constant("P", {a->sort(), integer}, context.Bool.sort()), info);
    tapis::Assertion fact(tapis::CHCClause{{}, context.Bool.True(), {}, ready});
    auto initial = p.apply({context.Array.constant(integer, zero), one});
    tapis::Assertion step(tapis::CHCClause{{}, context.Bool.True(), {ready}, initial});
    auto violation = context.Not(context.eq(context.select(a, zero), zero));
    tapis::Assertion query(tapis::CHCClause{{a, n}, violation, {p.apply({a, n})}, context.Bool.False()});
    tapis::Problem problem(context, {tapis::Predicate(ready), p}, {fact, step, query});
    const auto *flag = &problem.predicate_of(ready);
    const auto *predicate = &problem.predicate_of(initial);
    const auto &args = predicate->parameters();
    tapis::ai::AbstractInterpreter(tapis::AbsIntDomain::Octagon).run(problem);
    check(problem.preanalysis()->invariants.at(ready)->sy_equals(context.Bool.True()), "Lost a nullary fact");

    z3::context z3_context;
    ice::DatapointManager manager(z3_context);
    ice::Teacher teacher(problem, manager);
    auto valid = context.eq(context.select(args[0], zero), zero);
    ice::Hypothesis hypothesis{{flag, {flag, context.Bool.True()}}, {predicate, {predicate, valid}}};
    check(teacher.check(hypothesis).empty(), "Rejected an inductive array invariant");
    hypothesis.at(predicate) = ice::LambdaDefinition(predicate, context.Bool.False());
    auto examples = teacher.check(hypothesis);
    check(examples.size() == 1, "Missed a violated implication");
    const auto &points = examples.front()->datapoints();
    check(points.size() == 2 && points[0]->predicate() == flag && points[1]->predicate() == predicate,
          "Lost the nullary antecedent or array consequent");
    const auto &values = points[1]->values();
    const auto &array = values.arrays.at(args[0]);
    check(values.scalars.at(args[1])->equals(context.Int.value("1")) && array.size() == 1 &&
          array.front()->equals(context.Int.value("0")), "Incorrect array counterexample");
  }

  void check_signedness() {
    tf::Context context;
    auto x = context.Int.constant("x");
    tapis::ParameterInfo info;
    info.is_unsigned = true;
    tapis::Predicate p(context.UF.constant("P", {x->sort()}, context.Bool.sort()), {info});
    auto atom = p.apply({x});
    tapis::Assertion fact(tapis::CHCClause{{x}, context.Bool.True(), {}, atom});
    for(bool override_signed: {false, true}) {
      tapis::Problem::ArgumentSignedness flags;
      if(override_signed) {
        flags.emplace(atom, std::vector<bool>{false});
      }
      tapis::Problem problem(context, {p}, {fact}, flags);
      const auto *predicate = &problem.predicate_of(atom);
      auto candidate = context.ge(predicate->parameters()[0], context.Int.value("0")->expr());
      z3::context z3_context;
      ice::DatapointManager manager(z3_context);
      ice::Teacher teacher(problem, manager);
      auto examples = teacher.check({{predicate, {predicate, candidate}}});
      check(examples.empty() == !override_signed, "Ignored the argument signedness override");
    }
  }

}

int main() {
  check_analysis();
  check_shared_length();
  check_teacher();
  check_signedness();
}
