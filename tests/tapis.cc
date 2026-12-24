//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>
#include "termface/solvers/z3/solver.hh"
#include "tapis/analysis/absint/interpreter.hh"
#include "tapis/attributes/attribute.hh"
#include "tapis/diagramization/array_elimination.hh"
#include "tapis/diagramization/equality.hh"
#include "tapis/diagramization/pipeline.hh"
#include "tapis/diagramization/universal.hh"
#include "tapis/fe/c/frontend.hh"
#include "tapis/ice/teacher/teacher.hh"
#include "tapis/io/array_lowering.hh"
#include "tapis/quantifier.hh"
#include "tapis/tapis.hh"
#include "tapis/validation.hh"

namespace {

  namespace tf = termface::core;
  namespace attr = tapis::attributes;
  namespace diagramization = tapis::diagramization;
  namespace ice = tapis::ice;

  void check(bool result, const char *description) {
    if(!result) { throw std::runtime_error(description); }
  }

  void check_verification() {
    tf::Context context;
    auto boolean = context.Bool.sort();
    tapis::Predicate p(context.UF.constant("P", {boolean}, boolean));
    auto positive = p.apply({context.Bool.True()});
    auto negative = p.apply({context.Bool.False()});
    tapis::Assertion fact(tapis::CHCClause{{}, context.Bool.True(), {}, positive});
    auto query = [&](const tf::Expr &atom) {
      return tapis::Assertion(tapis::CHCClause{{}, context.Bool.True(), {atom}, context.Bool.False()});
    };

    tapis::Problem safe(context, {p}, {fact, query(negative)});
    auto result = tapis::Tapis(safe).verify();
    auto solution = std::get_if<tapis::Solution>(&result);
    check(solution && tapis::validate_solution(safe, *solution, 2000) == tapis::Validation::valid,
          "Tapis failed to distinguish the two Boolean inputs");

    tapis::Problem unsafe(context, {p}, {fact, query(positive)});
    check(std::holds_alternative<tapis::Unsafe>(tapis::Tapis(unsafe).verify()),
          "Tapis missed a query contradicting a fact");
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
      for(int i = 2; i <= 10; ++i) { args.push_back(context.Int.value(std::to_string(i))->expr()); }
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
      tapis::analysis::absint::AbstractInterpreter(domain).run(problem);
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
    tf::Context context;
    auto integer = context.Int.sort();
    auto array = context.SizedArray.sort(integer);
    auto symbol = context.UF.constant("Arrays", {array, array}, context.Bool.sort());
    tapis::Predicate arrays(symbol, {{"a"}, {"b"}});
    auto a = context.constant("a", array);
    auto b = context.constant("b", array);
    auto atom = arrays.apply({a, b});
    auto guard = context.eq(context.SizedArray.size(a), context.SizedArray.size(b));
    tapis::Assertion fact(tapis::CHCClause{{a, b}, guard, {}, atom});
    tapis::ProblemPipeline pipeline(tapis::Problem(context, {arrays}, {fact}));
    pipeline.analyze(tapis::analysis::absint::AbstractInterpreter(tapis::AbsIntDomain::Octagon));
    const auto &problem = pipeline.problem();
    const auto &predicate = problem.predicate_of(atom);
    const auto &length = predicate.length(0);

    z3::context z3_context;
    tapis::QuantifierManager manager(problem, 1);
    diagramization::Pipeline diagrams(z3_context);
    diagrams.add(std::make_unique<diagramization::Universal>(manager, true));
    diagrams.add(std::make_unique<diagramization::ArrayElimination>());
    diagrams.add(std::make_unique<diagramization::Equality>(problem, problem.preanalysis()->invariants));
    auto view = diagrams.project_views(problem).at(&predicate);
    check(view.aliases.size() == 1 && view.aliases.at(predicate.length(1)) == length,
          "Did not share the first length in the absence of a named bound");
    const auto &indices = manager.quantifiers(&predicate);
    check(view.dimensions.size() == 5 && indices.size() == 2 && indices[0]->array != indices[1]->array,
          "Sharing a length merged independent array reads");

    // Both orders of the two indices must be possible, even when the lengths agree.
    auto ordered = context.le(indices[0]->quantifier, indices[1]->quantifier);
    termface::solvers::z3::Solver solver(context);
    solver.add(problem.preanalysis()->invariants.at(symbol));
    solver.add(context.eq(length, context.Int.value("2")->expr()));
    solver.add(context.Not(manager.quantify(&predicate, ordered)));
    check(solver.check() == tf::CheckResult::sat, "Imposed an ordering across distinct arrays");

    ice::DatapointManager points(z3_context);
    auto one = context.Int.value("1");
    auto two = context.Int.value("2");
    auto left = context.SizedArray.value(integer, {one, two});
    auto right = context.SizedArray.value(integer, {two, one});
    auto sample = points.get_concrete_datapoint(&predicate, {left, right});
    check(points.get_concrete_datapoint(&predicate, {context.SizedArray.value(integer, {one, two}), right}) == sample,
          "Equal array values produced different concrete datapoints");
    auto positive = points.get_implication({}, sample);
    check(!diagrams.observe({positive}), "Rejected agreeing array lengths before projection");
    auto projected = diagrams.reduce(ice::DatapointConstraints{positive}).front();
    check(projected->datapoints().size() == 4, "Lost a combination of independent array cells");
    for(auto point: projected->datapoints()) {
      check(point->values().size() == 5 && point->values().at(length)->equals(two) &&
                    !point->values().count(predicate.length(1)),
            "Did not project a single shared length");
    }

    auto shorter = context.SizedArray.value(integer, {one});
    auto outside = points.get_concrete_datapoint(&predicate, {left, shorter});
    check(diagrams.observe({points.get_implication({outside}, nullptr)}), "Ignored nonmatching array lengths");
    diagrams.clear();
    check(diagrams.project_views(problem).at(&predicate).aliases.empty(), "Kept an invalid length alias");
    diagramization::Pipeline lengths(z3_context);
    lengths.add(std::make_unique<diagramization::ArrayElimination>());
    auto reduced = lengths.reduce(ice::DatapointConstraints{points.get_implication({}, outside)}).front();
    const auto &values = reduced->datapoints().front()->values();
    check(values.size() == 2 && values.at(length)->equals(two) && values.at(predicate.length(1))->equals(one),
          "Array elimination requires quantified reads to produce lengths");

    for(const auto &arguments: std::vector<std::vector<tf::Value>>{{left}, {left, one}}) {
      bool rejected = false;
      try {
        points.get_concrete_datapoint(&predicate, arguments);
      } catch(const std::invalid_argument &) { rejected = true; }
      check(rejected, "Accepted a concrete sample with the wrong arity or sort");
    }
  }

  void check_sized_arrays() {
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
    tapis::analysis::absint::AbstractInterpreter(tapis::AbsIntDomain::Octagon).run(problem);
    const auto *predicate = &problem.predicate_of(atom);
    const auto &args = predicate->parameters();
    check(args.size() == 3 && problem.preanalysis()->converged, "Unexpected SizedArray signature or analysis");

    z3::context z3_context;
    tapis::QuantifierManager manager(problem, 1);
    diagramization::Pipeline diagrams(z3_context);
    diagrams.add(std::make_unique<diagramization::Universal>(manager, true));
    diagrams.add(std::make_unique<diagramization::ArrayElimination>());
    diagrams.add(std::make_unique<diagramization::Equality>(problem, problem.preanalysis()->invariants));
    auto view = diagrams.project_views(problem).at(predicate);
    check(view.dimensions.size() == 5 && view.aliases.size() == 2 && view.aliases.at(predicate->length(0)) == args[2] &&
                  view.aliases.at(predicate->length(1)) == args[2],
          "Did not project both SizedArray lengths onto N");
    check(attr::project_term(view, context.SizedArray.size(args[0])) == args[2] &&
                  !attr::project_term(view, context.SizedArray.size(context.constant("a@0", a->sort()))),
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
    check(std::holds_alternative<ice::Valid>(check_candidate(valid)), "Rejected valid Int and Bool array reads");
    auto examples = std::get<ice::DatapointConstraints>(check_candidate(context.le(i, j)));
    check(examples.size() == 1, "Imposed an ordering across distinct sized arrays");
    const auto &sample = examples.front()->datapoints().at(0)->values();
    auto integers = std::dynamic_pointer_cast<tf::SizedArrayValue>(sample.at(args[0]));
    auto booleans = std::dynamic_pointer_cast<tf::SizedArrayValue>(sample.at(args[1]));
    check(sample.size() == args.size() && integers && booleans, "Lost native sized array arguments");
    auto size = integers->size();
    check(booleans->size() == size && sample.at(args[2])->equals(context.Int.value(std::to_string(size))),
          "Decoded array lengths disagree with the shared bound");
    check(size >= 2 && integers->elements()[0]->equals(context.Int.value("0")) &&
                  booleans->elements()[1]->equals(context.Bool.value(true)),
          "Incorrect sized array counterexample");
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
    auto properties = context.And(
            {context.eq(a, b), context.eq(arrays.size(updated), one),
             context.eq(arrays.select(updated, zero, zero), one), context.eq(arrays.select(past_end, zero, zero), one),
             context.eq(arrays.select(past_end, one, minus_one), minus_one),
             context.eq(arrays.select(arrays.store(updated, zero, minus_one), zero, zero), minus_one),
             context.eq(arrays.select(a, minus_one, one), one), context.eq(arrays.select(a, one, minus_one), minus_one),
             context.eq(arrays.store(a, one, zero), a), context.eq(arrays.store(a, minus_one, zero), a)});
    solver.add(context.Not(lowering.lower(properties)));
    check(solver.check() == tf::CheckResult::unsat, "Lowering changed finite reads, writes or equality");
  }

  void check_teacher() {
    tf::Context context;
    auto integer = context.Int.sort();
    auto zero = context.Int.value("0")->expr();
    auto a = context.SizedArray.constant("a", integer);
    auto ready = context.Bool.constant("ready");
    tapis::Predicate p(context.UF.constant("P", {a->sort()}, context.Bool.sort()));
    tapis::Assertion fact(tapis::CHCClause{{}, context.Bool.True(), {}, ready});
    auto initial = p.apply({context.SizedArray.value(integer, {context.Int.value("0")})->expr()});
    tapis::Assertion step(tapis::CHCClause{{}, context.Bool.True(), {ready}, initial});
    auto violation = context.Not(context.eq(context.SizedArray.select(a, zero, zero), zero));
    tapis::Assertion query(tapis::CHCClause{{a}, violation, {p.apply({a})}, context.Bool.False()});
    tapis::Problem problem(context, {tapis::Predicate(ready), p}, {fact, step, query});
    const auto *flag = &problem.predicate_of(ready);
    const auto *predicate = &problem.predicate_of(initial);
    const auto &args = predicate->parameters();
    tapis::analysis::absint::AbstractInterpreter(tapis::AbsIntDomain::Octagon).run(problem);
    check(problem.preanalysis()->invariants.at(ready)->sy_equals(context.Bool.True()), "Lost a nullary fact");

    z3::context z3_context;
    ice::DatapointManager manager(z3_context);
    ice::Teacher teacher(problem, manager);
    auto valid = context.eq(context.SizedArray.select(args[0], zero, zero), zero);
    ice::Hypothesis hypothesis{{flag, {flag, context.Bool.True()}}, {predicate, {predicate, valid}}};
    check(std::holds_alternative<ice::Valid>(teacher.check(hypothesis)), "Rejected an inductive array invariant");
    hypothesis.at(predicate) = ice::LambdaDefinition(predicate, context.Bool.False());
    auto examples = std::get<ice::DatapointConstraints>(teacher.check(hypothesis));
    check(examples.size() == 1, "Missed a violated implication");
    const auto &points = examples.front()->datapoints();
    check(points.size() == 2 && points[0]->predicate() == flag && points[1]->predicate() == predicate,
          "Lost the nullary antecedent or array consequent");
    const auto &values = points[1]->values();
    auto array = std::dynamic_pointer_cast<tf::SizedArrayValue>(values.at(args[0]));
    check(values.size() == 1 && array && array->size() == 1 &&
                  array->elements().front()->equals(context.Int.value("0")),
          "Incorrect array counterexample");
  }

  void check_array_bounds() {
    tf::Context context;
    auto array = context.SizedArray.sort(context.Int.sort());
    auto a = context.constant("a", array);
    auto zero = context.Int.value("0")->expr();
    auto empty = context.eq(context.SizedArray.size(a), zero);
    tapis::Predicate p(context.UF.constant("P", {array}, context.Bool.sort()));
    auto atom = p.apply({a});
    tapis::Assertion fact(tapis::CHCClause{{a}, empty, {}, atom});
    tapis::Assertion query(tapis::CHCClause{{a}, empty, {atom}, context.Bool.False()});
    auto problem = tapis::fe::c::with_domain_constraints(tapis::Problem(context, {p}, {fact, query}));
    for(auto interpretation: {context.Bool.True(), context.Bool.False()}) {
      check(tapis::validate_solution(problem, {{p.symbol(), interpretation}}, 2000) == tapis::Validation::valid,
            "A zero-length argument reached a C predicate");
    }

    tapis::Assertion local(tapis::CHCClause{{a}, empty, {}, context.Bool.False()});
    auto standalone = tapis::fe::c::with_domain_constraints(tapis::Problem(context, {}, {local}));
    check(tapis::validate_solution(standalone, {}, 2000) == tapis::Validation::invalid,
          "A C predicate bound was applied to a local array");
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
      if(override_signed) { flags.emplace(atom, std::vector<bool>{false}); }
      auto problem = tapis::fe::c::with_domain_constraints(tapis::Problem(context, {p}, {fact}, flags));
      const auto *predicate = &problem.predicate_of(atom);
      auto candidate = context.ge(predicate->parameters()[0], context.Int.value("0")->expr());
      z3::context z3_context;
      ice::DatapointManager manager(z3_context);
      ice::Teacher teacher(problem, manager);
      auto result = teacher.check({{predicate, {predicate, candidate}}});
      check(override_signed ? std::holds_alternative<ice::DatapointConstraints>(result)
                            : std::holds_alternative<ice::Valid>(result),
            "Ignored the argument signedness override");
    }
  }

} // namespace

int main() {
  check_verification();
  check_analysis();
  check_shared_length();
  check_sized_arrays();
  check_array_lowering();
  check_teacher();
  check_array_bounds();
  check_signedness();
}
