//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include <algorithm>
#include <sstream>
#include <stdexcept>
#include "tapis/fe/c/frontend.hh"
#include "tapis/pass.hh"
#include "tapis/preprocessing/predicate_pruning.hh"
#include "tapis/io/smtlib.hh"

namespace {

  namespace tf = termface::core;

  void check(bool result, const char *description) {
    if(!result) { throw std::runtime_error(description); }
  }

  template<typename Match>
  const tapis::CHCClause &find_clause(const tapis::Problem &problem, Match match) {
    for(const auto &assertion: problem.assertions()) {
      const auto &clause = assertion.chc().value();
      if(match(clause)) return clause;
    }
    throw std::runtime_error("Missing expected C verification condition");
  }

  bool has_conjunct(const tf::Expr &guard, const tf::Expr &term) {
    if(guard->sy_equals(term)) return true;
    auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(guard);
    if(!app || app->$operator() != guard->context().Bool.operators.And.get()) return false;
    for(const auto &argument: app->arguments()) {
      if(has_conjunct(argument, term)) return true;
    }
    return false;
  }

  void check_shared_bound() {
    tf::Context context;
    auto problem = tapis::fe::c::compile(context, R"(
      int main() {
        unsigned n;
        int a[n], b[n];
        while(n > 0) {
          assert(a[0] == b[0]);
          break;
        }
        return 0;
      }
    )",
                                         "shared.c");
    tapis::ProblemAnalysis().run(problem);
    check(problem.info()->theories.contains(tapis::Theory::array), "Missing array theory");
    const auto &entry = find_clause(problem, [&](const auto &clause) {
      return clause.is_fact() && problem.predicate_of(clause.head).kind() == tapis::PredicateKind::invariant;
    });
    const auto &invariant = problem.predicate_of(entry.head);
    check(invariant.parameters().size() == 3 && invariant.parameter_info(0).is_unsigned && !invariant.length(0) &&
                  invariant.length(1) && invariant.length(2) && invariant.length(1) != invariant.length(2),
          "Lost the shared bound or merged the two arrays");

    const auto &query = find_clause(problem, [&](const auto &clause) {
      return clause.is_query() && clause.body.size() == 1 && &problem.predicate_of(clause.body[0]) == &invariant;
    });
    const auto &inputs = tapis::arguments_of(entry.head);
    const auto &args = tapis::arguments_of(query.body[0]);
    check(entry.variables.size() == 3 && query.variables.size() == 3, "Incorrect universal closure");
    for(std::size_t i = 0; i < inputs.size(); ++i) {
      check(inputs[i] != args[i] && inputs[i]->sy_equals(args[i]), "SSA constant leaked across clauses");
      check(std::find(query.variables.begin(), query.variables.end(), args[i]) != query.variables.end(),
            "Predicate argument differs from its quantified symbol");
    }
    for(std::size_t i = 1; i < args.size(); ++i) {
      check(has_conjunct(entry.guard, context.eq(context.SizedArray.size(inputs[i]), inputs[0])) &&
                    has_conjunct(query.guard, context.eq(context.SizedArray.size(args[i]), args[0])),
            "Missing array bound on an invariant argument");
    }
  }

  void check_declaration_lengths() {
    tf::Context context;
    auto problem = tapis::fe::c::compile(context, R"(
      int main() {
        int n;
        _Bool flags[3];
        int a[n];
        n = 2;
        while(n > 0) {
          assert(flags[0] || a[0] == 0);
          break;
        }
        return 0;
      }
    )",
                                         "lengths.c");
    const auto &entry = find_clause(problem, [&](const auto &clause) {
      return clause.is_fact() && problem.predicate_of(clause.head).kind() == tapis::PredicateKind::invariant;
    });
    const auto &args = tapis::arguments_of(entry.head);
    check(args.size() == 3 && entry.variables.size() == 4, "Unexpected synthetic length parameter");
    auto three = context.Int.value("3")->expr();
    check(has_conjunct(entry.guard, context.eq(context.SizedArray.size(args[1]), three)), "Lost fixed length");
    auto original = context.Int.constant("n@0");
    auto size = context.SizedArray.size(args[2]);
    check(!args[0]->sy_equals(original) && has_conjunct(entry.guard, context.eq(size, original)) &&
                  !has_conjunct(entry.guard, context.eq(size, args[0])),
          "Reassignment changed a VLA length");

    std::ostringstream out;
    tapis::write_smtlib(problem, out);
    check(out.str().find("(Array Int Bool) Int") != std::string::npos &&
                  out.str().find("SizedArray") == std::string::npos,
          "Expected standard SMT-LIB array and length sorts");
  }

  void check_function_call() {
    tf::Context context;
    auto problem = tapis::fe::c::compile(context, R"(
      void update(int dst[], int src[], unsigned n) { dst[0] = src[0] + n; }
      int main() {
        int x;
        int a[3];
        update(a, a, x);
        assert(a[0] == x);
        return 0;
      }
    )",
                                         "call.c");
    const auto &call = find_clause(problem, [&](const auto &clause) {
      return clause.is_fact() && problem.predicate_of(clause.head).name() == "update@pre";
    });
    const auto &inputs = tapis::arguments_of(call.head);
    check(inputs.size() == 3 && inputs[0] == inputs[1], "Repeated array argument lost symbol identity");
    check(problem.predicate_of(call.head).parameter_info(2).is_unsigned && !problem.is_unsigned_argument(call.head, 2),
          "Lost signed actual argument at an unsigned formal");

    const auto &rule = find_clause(problem, [&](const auto &clause) {
      return !clause.is_query() && problem.predicate_of(clause.head).name() == "update@summary";
    });
    const auto &summary = problem.predicate_of(rule.head);
    check(summary.parameters().size() == 4 && summary.parameter_info(0).is_shadow &&
                  !summary.parameter_info(1).is_shadow && !summary.parameter_info(3).is_shadow &&
                  problem.is_unsigned_argument(rule.head, 2),
          "Incorrect summary parameters for a modified array");
  }

  void check_specification_binders() {
    tf::Context context;
    auto problem = tapis::fe::c::compile(context, R"c(
      int main() {
        int x;
        assert_exp("(exists ((x@0 Int)) (= x x@0))");
      }
    )c",
                                         "binders.c");
    const auto &query = find_clause(problem, [](const auto &clause) { return clause.is_query(); });
    auto negated = std::dynamic_pointer_cast<tf::OpAppExpr>(query.guard);
    check(query.variables.size() == 1 && negated && negated->$operator() == context.Bool.operators.Not.get(),
          "Specification captured a free SSA variable");
    auto quantified = std::dynamic_pointer_cast<tf::QuantifiedExpr>(negated->arguments().at(0));
    check(quantified && quantified->quantifier() == tf::Quantifier::exists && quantified->variables().size() == 1,
          "Lost specification quantifier");
    const auto &bound = quantified->variables().front();
    const auto &free = query.variables.front();
    check(!bound->sy_equals(free) && quantified->formula()->sy_equals(context.eq(free, bound)),
          "Specification binder collides with SSA variable");
  }

  void check_aggregate_sorts() {
    for(auto term: {"(sum a 0)", "(count a 0 2)", "(sum b 0 2)", "(count a 0 2 true)", "(sum a false 2)"}) {
      tf::Context context;
      auto source = std::string("int main() { int a[2]; _Bool b[2]; assert_exp(\"(= ") + term + " 0)\"); }";
      try {
        tapis::fe::c::compile(context, source, "invalid-aggregate.c");
      } catch(const std::invalid_argument &) { continue; }
      throw std::runtime_error(std::string("Accepted ill-typed aggregate ") + term);
    }
  }

  void check_unsigned_literal() {
    tf::Context context;
    auto problem = tapis::fe::c::compile(context, R"(
      int main() {
        unsigned x = 4294967295U;
        assert(x > 0U);
      }
    )",
                                         "unsigned.c");
    std::ostringstream out;
    tapis::write_smtlib(problem, out);
    check(out.str().find("4294967295") != std::string::npos, "Unsigned literal was sign-extended");
  }

  void check_query_selection() {
    tf::Context context;
    const std::string source = "int main() { int a[3]; int x = a[1]; }";
    auto defaults = tapis::fe::c::compile(context, source, "read.c");
    check(!defaults.predicates().empty(), "Compiler pruned the original problem");
    tapis::preprocessing::PredicatePruning prune;
    defaults = prune.transform(defaults);
    check(defaults.assertions().empty() && defaults.predicates().empty(), "Unexpected default bounds query");
    tapis::fe::c::Options options;
    options.weaknesses = {tapis::fe::c::Weakness::buffer_over_read};
    auto reads = tapis::fe::c::compile(context, source, "read.c", options);
    reads = prune.transform(reads);
    check(reads.assertions().size() == 1 && reads.assertions().front().chc()->is_query(),
          "Expected one upper bound query for the array read");

    auto guarded = tapis::fe::c::compile(context, R"(
      int main() {
        int i, a[3];
        if(i < 3 && a[i] > 0) return 1;
        if(i >= 3 || a[i] < 0) return 2;
        return 0;
      }
    )",
                                         "guarded.c", options);
    auto i = context.Int.constant("i@0");
    auto three = context.Int.value("3")->expr();
    guarded = prune.transform(guarded);
    const auto &queries = guarded.assertions();
    check(queries.size() == 2 && has_conjunct(queries[0].chc()->guard, context.lt(i, three)) &&
                  has_conjunct(queries[1].chc()->guard, context.Not(context.ge(i, three))),
          "Short-circuited reads produced unguarded bounds queries");

    auto conditional = tapis::fe::c::compile(context, R"(
      int main() {
        int i, a[3];
        int x = i && a[i];
        int y = i || a[i];
        int z = i ? a[i] : a[0];
        return 0;
      }
    )",
                                             "conditional.c", options);
    auto nonzero = context.Not(context.eq(i, context.Int.value("0")->expr()));
    conditional = prune.transform(conditional);
    const auto &reads_by_branch = conditional.assertions();
    check(reads_by_branch.size() == 4 && has_conjunct(reads_by_branch[0].chc()->guard, nonzero) &&
                  has_conjunct(reads_by_branch[1].chc()->guard, context.Not(nonzero)) &&
                  has_conjunct(reads_by_branch[2].chc()->guard, nonzero) &&
                  has_conjunct(reads_by_branch[3].chc()->guard, context.Not(nonzero)),
          "An integer condition failed to guard a conditional array read");
  }

} // namespace

int main() {
  check_shared_bound();
  check_declaration_lengths();
  check_function_call();
  check_specification_binders();
  check_aggregate_sorts();
  check_unsigned_literal();
  check_query_selection();
}
