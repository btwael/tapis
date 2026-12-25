//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include <sstream>
#include <stdexcept>
#include <string>
#include "tapis/aggregation/term.hh"
#include "tapis/fe/c/frontend.hh"
#include "tapis/fe/smtlib/frontend.hh"
#include "tapis/io/smtlib.hh"
#include "tapis/pass.hh"

namespace {

  namespace tf = termface::core;
  using tapis::fe::smtlib::parse;

  void check(bool result, const char *description) {
    if(!result) { throw std::runtime_error(description); }
  }

  void check_clauses(tf::Context &context) {
    auto problem = parse(context, R"(
      (set-logic HORN)
      (declare-fun step (Int (Array Int Int)) Bool)
      (declare-const error Bool)
      (assert (step 0 ((as const (Array Int Int)) 0)))
      (assert (forall ((i Int)) (forall ((a (Array Int Int)))
        (let ((next (store a i i))) (=> (and (step i a) (< i 5)) (step (+ i 1) next))))))
      (assert (forall ((a (Array Int Int)))
        (=> (and (step 1 a) (step 2 a) (distinct (select a 0) 0)) error)))
      (assert (not error))
      (check-sat)
      (exit)
    )");
    tapis::ProblemAnalysis().run(problem);
    const auto &info = *problem.info();
    check(info.is_chc && !info.is_linear && info.facts == 1 && info.rules == 2 && info.queries == 1,
          "Incorrect Horn clause structure");
    const auto &step = problem.predicates().front();
    check(step.parameter_info(0).name == "i" && step.parameter_info(1).name == "a",
          "Missing parameter names inferred from variable occurrences");
    check(step.parameters()[1]->sort()->is_array() && !step.length(1), "Introduced a length for a total array");
    const auto &clauses = problem.assertions();
    const auto &rule = *clauses[1].chc();
    check(rule.variables.size() == 2 && rule.body.size() == 1 && &problem.predicate_of(rule.head) == &step,
          "Lost a quantifier or predicate application");
    check(clauses[2].chc()->body.size() == 2 && clauses[3].chc()->body.front() == problem.predicates()[1].symbol(),
          "Lost repeated body atoms or a nullary predicate");
  }

  void check_scope(tf::Context &context) {
    auto problem = parse(context, R"(
      (push 1)
      (declare-fun p (Int) Bool)
      (assert (p 7))
      (pop 1)
      (declare-const p Bool)
      (declare-fun |array invariant| ((Array Int Bool)) Bool)
      (assert (forall ((p Bool)) (=> p (|array invariant| ((as const (Array Int Bool)) p)))))
      (assert (forall ((a (Array Int Bool))) (or (not (|array invariant| a)) (select a (- 1)))))
      (check-sat)
    )");
    check(problem.predicates().size() == 2 && problem.assertions().size() == 2, "Leaked a popped declaration");
    check(problem.assertions().front().chc()->is_fact(), "Confused a bound variable with a predicate");
    const auto &query = *problem.assertions().back().chc();
    check(query.is_query() && query.body.size() == 1 &&
                  context.to_string(query.guard).find("select") != std::string::npos,
          "Failed to convert a theory conclusion into a query");
  }

  void check_round_trip(tf::Context &context) {
    auto source = tapis::fe::c::compile(context, R"(
      int main() {
        int n;
        assume(n > 0);
        int a[n];
        for(int i = 0; i < n; ++i) { a[i] = 0; }
        assert(a[n - 1] == 0);
        return 0;
      }
    )",
                                        "init.c");
    std::ostringstream stream;
    tapis::write_smtlib(source, stream);
    auto imported = parse(context, stream.str(), "init.smt2");
    check(source.assertions().size() == imported.assertions().size(), "Changed clause count during round trip");
    bool sized = false, ordinary = false;
    for(const auto &predicate: source.predicates()) {
      for(const auto &parameter: predicate.parameters()) { sized |= parameter->sort()->is_sized_array(); }
    }
    for(const auto &predicate: imported.predicates()) {
      for(std::size_t i = 0; i < predicate.parameters().size(); ++i) {
        if(predicate.parameters()[i]->sort()->is_array()) {
          ordinary = true;
          check(predicate.parameter_info(i).name == "a", "C export lost the array selector name");
        }
      }
    }
    check(sized && ordinary, "Expected SizedArray in C and ordinary Array in SMT-LIB");
  }

  void check_shadowing(tf::Context &context) {
    auto problem = parse(context, R"(
      (assert (forall ((i Int)) (=> (= i 0) (forall ((i Int)) (= i 0)))))
      (check-sat)
    )");
    const auto &clause = *problem.assertions().front().chc();
    const auto &variables = clause.variables;
    check(variables.size() == 2 && !variables[0]->sy_equals(variables[1]),
          "Shadowed binders became the same free constant");
    auto witness = context.eval(clause.guard,
                                {{variables[0], context.Int.value("0")}, {variables[1], context.Int.value("1")}});
    check(witness->sy_equals(context.Bool.True()), "Lost a counterexample when opening nested binders");
  }

  void check_aggregates(tf::Context &context) {
    using tapis::aggregation::Term;
    auto verify = [&](const tapis::Problem &problem) {
      check(problem.predicates().size() == 1, "A helper appeared as a predicate");
      const auto &clause = *problem.assertions().front().chc();
      const auto &args = tapis::arguments_of(clause.head);
      auto sum = Term::match(args.at(0)), count = Term::match(args.at(1));
      check(sum && sum->native() && sum->kind() == Term::Kind::sum, "Missing native sum");
      check(count && count->native() && count->kind() == Term::Kind::count, "Missing native count");
      auto minus_one = context.Int.value("-1")->expr();
      check(context.eval(sum->lower())->sy_equals(minus_one), "Clipped a negative bound");
      check(count->counted_value()->sy_equals(sum->expression()), "Lost a nested aggregate in a count target");
      check(count->array() == clause.variables.front(), "Lost the quantified array binding");
    };
    auto source = parse(context, R"(
      (declare-fun result (Int Int) Bool)
      (define-fun total ((x (Array Int Int))) Int (sum x (- 1) 3))
      (assert (forall ((a (Array Int Int)))
        (let ((s (total a))) (result s (count a (- 2) 4 s)))))
    )");
    verify(source);
    std::ostringstream stream;
    tapis::write_smtlib(source, stream);
    verify(parse(context, stream.str()));

    auto program = tapis::fe::c::compile(context, R"C(
      int main() {
        int a[4], i;
        assert_exp("(= (sum a 0 i) (count a 0 i 0))");
        return 0;
      }
    )C",
                                         "aggregates.c");
    std::ostringstream exported;
    tapis::write_smtlib(program, exported);
    auto imported = parse(context, exported.str());
    auto guard = context.to_string(imported.assertions().front().chc()->guard);
    check(guard.find("(sum a@0 0 (ite") != std::string::npos && guard.find("(count a@0 0 (ite") != std::string::npos,
          "Lost clipped prefixes in an imported C assertion");

    auto shadowed = parse(context, R"(
      (push 1)
      (assert (= (sum ((as const (Array Int Int)) 0) 0 1) 0))
      (pop 1)
      (declare-fun sum (Int) Bool)
      (assert (sum 4))
    )");
    check(shadowed.predicates().size() == 1 && shadowed.predicates()[0].name() == "sum",
          "Confused a user predicate with an aggregate");
  }

  void check_quantified_guard(tf::Context &context) {
    auto problem = parse(context, R"(
      (declare-fun p ((Array Int Int)) Bool)
      (assert (forall ((a (Array Int Int)))
        (=> (and (p a) (not (forall ((k Int)) (= (select a k) 0)))) false)))
    )");
    const auto &query = *problem.assertions().front().chc();
    check(query.variables.size() == 1 && context.to_string(query.guard).find("forall") != std::string::npos,
          "A quantified theory guard lost its binder");
  }

  void check_invalid(tf::Context &context) {
    for(auto input: {"(declare-const p Bool) (declare-const q Bool) (assert (or p q))",
                     "(declare-const p Bool) (declare-fun f (Bool) Bool) (assert (f p))",
                     "(declare-const p Bool) (assert (= p false))", "(declare-fun f (Int) Int)",
                     "(declare-fun p ((Array Bool Int)) Bool)", "(declare-fun p (Real) Bool)",
                     "(check-sat) (assert false)", "(assert (= (sum ((as const (Array Int Bool)) true) 0 3) 2))",
                     "(assert (= (count ((as const (Array Int Int)) 0) 0 3) 3))",
                     "(define-fun-rec !sum.prefix!2 ((a (Array Int Int)) (n Int)) Int "
                     "(ite (<= n 0) 0 (let ((i (- n 1))) (+ (!sum.prefix!2 a i) 1))))"}) {
      try {
        parse(context, input, "invalid.smt2");
      } catch(const std::runtime_error &error) {
        check(std::string(error.what()).starts_with("invalid.smt2:"), "Missing source location");
        continue;
      }
      throw std::runtime_error(std::string("Accepted unsupported input ") + input);
    }
  }

} // namespace

int main() {
  tf::Context context;
  check_clauses(context);
  check_scope(context);
  check_shadowing(context);
  check_quantified_guard(context);
  check_round_trip(context);
  check_aggregates(context);
  check_invalid(context);
}
