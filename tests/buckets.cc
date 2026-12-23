//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include <stdexcept>
#include <vector>
#include "tapis/analysis/buckets.hh"
#include "tapis/bucket.hh"
#include "hcvc/program/variable.hh"
#include "tapis/engines/attributes/enumerator.hh"
#include "tapis/engines/hornice/qdt/diagramization/array_elimination.hh"
#include "tapis/engines/hornice/qdt/diagramization/universal.hh"
#include "tapis/engines/outputs.hh"

namespace {

  namespace tf = termface::core;
  using Buckets = std::vector<tapis::BucketId>;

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
    throw std::runtime_error("Expected an invalid bucket count to be rejected");
  }

  void check_roles(tf::Context &context) {
    auto integer = context.Int.sort();
    auto array = context.Array.sort(integer, integer);
    auto symbol = context.UF.constant("P", {integer, array, integer, integer, integer, integer, integer},
                                      context.Bool.sort());
    std::vector<tapis::ParameterInfo> info(7);
    info[1].size_parameter = 0;
    tapis::Predicate p(symbol, info);
    tapis::Predicate q(context.UF.constant("Q", {integer, integer, integer}, context.Bool.sort()));
    auto n = context.Int.constant("n");
    auto a = context.Array.constant("a", integer, integer);
    auto i = context.Int.constant("i");
    auto value = context.Int.constant("value");
    auto unused = context.Int.constant("unused");
    auto mixed = context.Int.constant("mixed");
    auto bound = context.Int.constant("bound");
    auto zero = context.Int.value("0")->expr();
    auto one = context.Int.value("1")->expr();
    auto two = context.Int.value("2")->expr();
    auto guard = context.eq(context.select(a, mixed), mixed);
    auto initial = p.apply({n, context.store(a, i, value), i, value, unused, mixed, mixed});
    tapis::Assertion fact(tapis::CHCClause{{n, a, i, value, unused, mixed}, guard, {}, initial});

    // Reusing the same literal in every scalar position must not merge their roles.
    auto zeros = p.apply({zero, a, zero, zero, zero, zero, zero});
    tapis::Assertion reset(tapis::CHCClause{{a}, context.Bool.True(), {}, zeros});
    auto before = p.apply({n, a, i, value, unused, mixed, mixed});
    auto after = q.apply({value, context.add(bound, one), context.div(context.mul(two, n), two)});
    tapis::Assertion rule(tapis::CHCClause{{n, a, i, value, unused, mixed, bound}, context.lt(i, bound),
                                         {before}, after});
    tapis::ProblemPipeline pipeline(tapis::Problem(context, {p, q}, {rule, reset, fact}));
    pipeline.analyze(tapis::analysis::BucketAnalysis());
    const auto &predicates = pipeline.problem().predicates();
    Buckets expected{tapis::index_bucket, tapis::ordinary_bucket, tapis::index_bucket, tapis::data_bucket,
                     tapis::ordinary_bucket, tapis::mixed_bucket(5), tapis::mixed_bucket(6)};
    check(predicates[0].parameter_buckets() == expected, "Incorrect roles for array accesses or explicit length");
    check(predicates[0].view().buckets == expected, "Default view lost inferred buckets");
    check(predicates[0].parameter_buckets()[5] != predicates[0].parameter_buckets()[6], "Shared mixed bucket");
    check(predicates[1].parameter_buckets() == Buckets{tapis::data_bucket, tapis::index_bucket, tapis::index_bucket},
          "Roles did not propagate through a call, bound comparison or arithmetic");
  }

  void check_scopes(tf::Context &context) {
    auto integer = context.Int.sort();
    auto a = context.Array.constant("a", integer, integer);
    auto x = context.Int.constant("x");
    auto zero = context.Int.value("0")->expr();
    tapis::Predicate p(context.UF.constant("Outer", {integer}, context.Bool.sort()));
    tapis::Predicate q(context.UF.constant("Inner", {integer}, context.Bool.sort()));

    // Both binders deliberately use the very same Termface constant.
    auto inner = context.forall({x}, context.implies(context.eq(context.select(a, zero), x), q.apply({x})));
    auto outer = context.implies(context.eq(context.select(a, x), zero), p.apply({x}));
    tapis::Assertion assertion(context.forall({a, x}, context.And(outer, inner)));
    tapis::Problem problem(context, {p, q}, {assertion});
    tapis::analysis::BucketAnalysis().run(problem);
    check(problem.predicates()[0].parameter_buckets() == Buckets{tapis::index_bucket}, "Outer role was shadowed");
    check(problem.predicates()[1].parameter_buckets() == Buckets{tapis::data_bucket}, "Inner scope leaked");
  }

  void check_sized_arrays(tf::Context &context) {
    auto integer = context.Int.sort();
    auto a = context.SizedArray.constant("s", integer);
    auto i = context.Int.constant("i");
    auto j = context.Int.constant("j");
    auto value = context.Int.constant("value");
    auto zero = context.Int.value("0")->expr();
    auto updated = context.SizedArray.store(a, i, value);
    auto read = context.SizedArray.select(updated, j, zero);
    auto symbol = context.UF.constant("Sized", {integer, integer, integer, integer, integer}, context.Bool.sort());
    tapis::Predicate p(symbol);
    auto atom = p.apply({context.SizedArray.size(a), i, j, value, read});
    tapis::Assertion fact(tapis::CHCClause{{a, i, j, value}, context.Bool.True(), {}, atom});
    tapis::Problem problem(context, {p}, {fact});
    tapis::analysis::BucketAnalysis().run(problem);
    Buckets expected{tapis::index_bucket, tapis::index_bucket, tapis::index_bucket, tapis::data_bucket,
                     tapis::data_bucket};
    check(problem.predicates()[0].parameter_buckets() == expected, "Incorrect SizedArray roles");
  }

  void check_diagramization() {
    namespace qdt = tapis::HornICE::qdt;
    hcvc::Context source;
    auto &types = source.type_manager();
    hcvc::Variable n("n", types.uint_type(), source);
    hcvc::Variable array("a", types.get_array_type(types.int_type()), source);
    array.carry_size_variable(&n);
    hcvc::Variable value("value", types.int_type(), source);
    hcvc::InvariantPredicate p("arrays", {&array, &n, &value});
    auto a = hcvc::VariableConstant::create(&array, 0, source);
    auto size = hcvc::VariableConstant::create(&n, 0, source);
    auto zero = hcvc::IntegerLiteral::get("0", types.int_type(), source);
    auto read = source.apply("[]", {a, zero});
    auto atom = std::make_shared<hcvc::PredicateApplication>(&p, std::vector<hcvc::Expr>{a, size, read}, source);
    hcvc::Clause fact({}, {}, atom, source);
    hcvc::ClauseSet clauses;
    clauses.add(&fact);
    auto &buckets = tapis::get_outputs().buckets;
    buckets = tapis::infer_buckets(clauses);
    qdt::QuantifierManager manager(1);
    manager.set_context(source);
    manager.set_predicates({&p});
    manager.setup();
    check(manager.injected_accesses(&p).size() == 1 && manager.injected_accesses(&p).front()->quantifier == &n,
          "Injected an access using an array value as an index");
    check(tapis::is_index_candidate(tapis::mixed_bucket(2)) && tapis::is_index_candidate(tapis::ordinary_bucket),
          "Lost potential index bounds");
    z3::context context;
    qdt::DiagramPipeline pipeline(context);
    pipeline.add(std::make_unique<qdt::UniversalDiagramization>(manager, true));
    pipeline.add(std::make_unique<qdt::ArrayEliminationDiagramization>());
    auto view = pipeline.project_views(buckets).at(&p);
    auto first = manager.quantifiers(&p).front();
    check(view.dimensions == std::vector<const hcvc::Variable *>{&n, &value, first->quantifier, first->accessor},
          "Projected dimensions do not match sampled values");
    check(view.buckets == Buckets{tapis::index_bucket, tapis::data_bucket, tapis::index_quantifier_bucket,
                                  tapis::data_bucket}, "Incorrect roles after array elimination");
    manager.increase(1);
    view = pipeline.project_views(buckets).at(&p);
    check(view.buckets == Buckets{tapis::index_bucket, tapis::data_bucket, tapis::index_quantifier_bucket,
                                  tapis::data_bucket, tapis::index_quantifier_bucket, tapis::data_bucket},
          "Stale quantifier roles");
    check(buckets.at(&p) == Buckets{tapis::ordinary_bucket, tapis::index_bucket, tapis::data_bucket},
          "Changed source buckets");
    buckets.clear();
  }

  void check_enumeration() {
    namespace qdt = tapis::HornICE::qdt;
    using Domain = tapis::AttributeDomain;
    hcvc::Context source;
    auto integer = source.type_manager().int_type();
    hcvc::Variable i("i", integer, source), k("k", integer, source), value("value", integer, source);
    hcvc::Variable a("a", integer, source), b("b", integer, source);
    hcvc::Variable flag("flag", source.type_manager().bool_type(), source);
    hcvc::InvariantPredicate p("enumeration", {&i, &value, &a, &b, &flag});
    tapis::LearningView view{{&i, &k, &value, &a, &b, &flag},
                             {tapis::index_bucket, tapis::index_quantifier_bucket, tapis::data_bucket,
                              tapis::mixed_bucket(2), tapis::mixed_bucket(3), tapis::ordinary_bucket}};
    auto &options = tapis::get_options().ice.learner;
    auto saved = options;
    options.index_domains = {Domain::Equality, Domain::Kmod0};
    options.data_domains = {Domain::Equality, Domain::Octahedron};
    for(bool mix: {false, true}) {
      options.mix_data_indexes = mix;
      qdt::EnumerationTerms terms(view, source);
      qdt::AttributeManager manager;
      qdt::EnumerationTerms::Enumerators indices, data;
      terms.create_enumerators(&p, manager, source, indices, data);
      std::size_t equalities = 0;
      bool modulo = false;
      for(const auto &enumerator: indices) {
        if(dynamic_cast<qdt::Kmod0Enumerator *>(enumerator.get())) {
          modulo = true;
          check(enumerator->terms().size() == 1 && hcvc::get_variables(enumerator->terms()[0]).count(&k),
                "Modulo domain used a non-quantifier");
        } else if(!enumerator->has_terminated()) {
          enumerator->enumerate();
          equalities += enumerator->attributes().size();
        }
      }
      check(modulo && equalities == (mix ? 10 : 1), "Incorrect cross-bucket comparisons");
      check(terms.data().size() == 1, "Mixing lost data placeholders");
      std::size_t flags = 0;
      for(const auto &enumerator: data) {
        if(!enumerator->has_terminated()) {
          enumerator->enumerate();
          flags += enumerator->attributes().size();
        }
      }
      check(flags == 1, "Expected only a Boolean attribute for a singleton data bucket");
    }
    options = saved;
  }

  void check_projection(tf::Context &context) {
    auto integer = context.Int.sort();
    tapis::Predicate p(context.UF.constant("Projection", {integer, integer}, context.Bool.sort()));
    const auto &parameters = p.parameters();
    auto k = context.Int.constant("k");
    p.set_view({{parameters[1], k, parameters[0]},
                {tapis::ordinary_bucket, tapis::index_quantifier_bucket, tapis::ordinary_bucket}});
    p.set_parameter_buckets({tapis::index_bucket, tapis::data_bucket});
    check(p.view().buckets == Buckets{tapis::data_bucket, tapis::index_quantifier_bucket, tapis::index_bucket},
          "Parameter update lost the projected order or the quantifier bucket");
    p.set_view({{parameters[1]}, {}});
    check(p.view().buckets == Buckets{tapis::data_bucket}, "Projection did not derive parameter buckets");
    expect_invalid([&] { p.set_view({parameters, {tapis::index_bucket}}); });
    expect_invalid([&] { p.set_parameter_buckets({tapis::index_bucket}); });
  }

}

int main() {
  tf::Context context;
  check_roles(context);
  check_scopes(context);
  check_sized_arrays(context);
  check_projection(context);
  check_diagramization();
  check_enumeration();
}
