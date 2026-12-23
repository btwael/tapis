//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include <algorithm>
#include <stdexcept>
#include <string>
#include <vector>
#include "termface/solvers/z3/solver.hh"
#include "tapis/array_lowering.hh"
#include "tapis/engines/ai/ai.hh"
#include "tapis/engines/attributes/attribute.hh"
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

  void check_sized_arrays() {
    namespace qdt = ice::qdt;
    tf::Context context;
    auto a = context.SizedArray.constant("a", context.Int.sort());
    auto b = context.SizedArray.constant("b", context.Bool.sort());
    auto n = context.Int.constant("N");
    auto zero = context.Int.value("0")->expr();
    auto one = context.Int.value("1")->expr();
    auto symbol = context.UF.constant("Sized", {a->sort(), b->sort(), n->sort()}, context.Bool.sort());
    tapis::Predicate arrays(symbol, {{"a"}, {"b"}, {"N"}});
    auto guard = context.And({context.eq(context.SizedArray.size(a), n), context.eq(context.SizedArray.size(b), n),
                              context.gt(n, one), context.eq(context.SizedArray.select(a, zero, zero), zero),
                              context.SizedArray.select(b, one, context.Bool.False())});
    auto atom = arrays.apply({a, b, n});
    tapis::Assertion fact(tapis::CHCClause{{a, b, n}, guard, {}, atom});
    tapis::Problem problem(context, {arrays}, {fact});
    tapis::ai::AbstractInterpreter(tapis::AbsIntDomain::Octagon).run(problem);
    const auto *predicate = &problem.predicate_of(atom);
    const auto &args = predicate->parameters();
    check(args.size() == 3 && problem.preanalysis()->converged, "Unexpected SizedArray signature or analysis");

    z3::context z3_context;
    qdt::QuantifierManager manager(problem, 1);
    qdt::DiagramPipeline diagrams(z3_context);
    diagrams.add(std::make_unique<qdt::UniversalDiagramization>(manager, true));
    diagrams.add(std::make_unique<qdt::ArrayEliminationDiagramization>());
    diagrams.add(std::make_unique<qdt::EqualityDiagramization>(problem, problem.preanalysis()->invariants));
    auto view = diagrams.project_views(problem).at(predicate);
    check(view.dimensions.size() == 5 && view.aliases.size() == 2 && view.aliases.at(predicate->length(0)) == args[2]
          && view.aliases.at(predicate->length(1)) == args[2], "Did not project both SizedArray lengths onto N");
    check(qdt::project_term(view, context.SizedArray.size(args[0])) == args[2] &&
          !qdt::project_term(view, context.SizedArray.size(context.constant("a@0", a->sort()))),
          "Length projection lost array identity");

    ice::DatapointManager points(z3_context);
    ice::Teacher teacher(problem, points);
    const auto &indices = manager.quantifiers(predicate);
    check(indices.size() == 2, "Expected independent indices for both arrays");
    auto i = indices[0]->quantifier, j = indices[1]->quantifier;
    auto reads = context.And(context.eq(indices[0]->accessor, zero), indices[1]->accessor);
    auto valid = context.implies(context.And(context.eq(i, zero), context.eq(j, one)), reads);
    auto check_candidate = [&](const tf::Expr &body) {
      return teacher.check({{predicate, {predicate, manager.quantify(predicate, body), true}}});
    };
    check(check_candidate(valid).empty(), "Rejected valid Int and Bool array reads");
    auto examples = check_candidate(context.le(i, j));
    check(examples.size() == 1, "Imposed an ordering across distinct sized arrays");
    const auto &sample = examples.front()->datapoints().at(0)->values();
    auto size = sample.arrays.at(args[0]).size();
    auto length = context.Int.value(std::to_string(size));
    check(sample.scalars.at(predicate->length(0))->equals(length) &&
          sample.scalars.at(predicate->length(1))->equals(length) && sample.scalars.at(args[2])->equals(length),
          "Decoded array lengths disagree with the shared bound");
    check(size >= 2 && sample.arrays.at(args[1]).size() == size &&
          sample.arrays.at(args[0])[0]->equals(context.Int.value("0")) &&
          sample.arrays.at(args[1])[1]->equals(context.Bool.value(true)), "Incorrect sized array counterexample");
    check(!diagrams.observe(examples) && diagrams.reduce(examples).at(0)->datapoints().size() == size * size,
          "Lost independent combinations of sampled cells");
  }

  void check_array_lowering() {
    tf::Context context;
    auto a = context.SizedArray.constant("a", context.Int.sort());
    auto b = context.SizedArray.constant("b", context.Int.sort());
    auto zero = context.Int.value("0")->expr();
    auto one = context.Int.value("1")->expr();
    auto minus_one = context.Int.value("-1")->expr();
    tapis::ArrayLowering lowering(context);
    auto terms = lowering.expand({a, b, context.Int.constant("a!size")});
    check(terms.size() == 5 && !terms[1]->sy_equals(terms[4]), "Length captured a source name");

    termface::solvers::z3::Solver solver(context);
    solver.add(context.eq(terms[1], one));
    solver.add(context.eq(terms[3], one));
    solver.add(context.eq(context.select(terms[0], zero), context.select(terms[2], zero)));
    solver.add(context.Not(context.eq(context.select(terms[0], one), context.select(terms[2], one))));
    check(solver.check() == tf::CheckResult::sat, "Could not construct arrays with different tails");

    auto &arrays = context.SizedArray;
    auto updated = arrays.store(a, zero, one);
    auto past_end = arrays.store(updated, one, zero);
    auto properties = context.And({
        context.eq(a, b),
        context.eq(arrays.size(updated), one),
        context.eq(arrays.select(updated, zero, zero), one),
        context.eq(arrays.select(past_end, zero, zero), one),
        context.eq(arrays.select(past_end, one, minus_one), minus_one),
        context.eq(arrays.select(arrays.store(updated, zero, minus_one), zero, zero), minus_one),
        context.eq(arrays.select(a, minus_one, one), one),
        context.eq(arrays.select(a, one, minus_one), minus_one),
        context.eq(arrays.store(a, one, zero), a),
        context.eq(arrays.store(a, minus_one, zero), a)
    });
    solver.add(context.Not(lowering.lower(properties)));
    check(solver.check() == tf::CheckResult::unsat, "Lowering changed finite reads, writes or equality");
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
  check_sized_arrays();
  check_array_lowering();
  check_teacher();
  check_signedness();
}
