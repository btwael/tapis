//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include "termface/core/context.hh"
#include "tapis/analysis/buckets.hh"
#include "tapis/bucket.hh"
#include "tapis/engines/attributes/attribute_manager.hh"
#include "tapis/engines/attributes/domains/modulo.hh"
#include "tapis/engines/attributes/enumeration_terms.hh"
#include "tapis/engines/attributes/enumerator.hh"
#include "tapis/engines/hornice/qdt/diagramization/array_elimination.hh"
#include "tapis/engines/hornice/qdt/diagramization/universal.hh"
#include "tapis/options.hh"

namespace {

  namespace tf = termface::core;
  using Buckets = std::vector<tapis::BucketId>;

  void check(bool result, const char *description) {
    if(!result) { throw std::runtime_error(description); }
  }

  template<typename Action>
  void expect_invalid(Action action) {
    try {
      action();
    } catch(const std::invalid_argument &) { return; }
    throw std::runtime_error("Expected invalid input to be rejected");
  }

  void check_roles(tf::Context &context) {
    auto integer = context.Int.sort();
    auto array = context.SizedArray.sort(integer);
    auto symbol = context.UF.constant("P", {integer, array, integer, integer, integer, integer, integer},
                                      context.Bool.sort());
    tapis::Predicate p(symbol);
    tapis::Predicate q(context.UF.constant("Q", {integer, integer, integer}, context.Bool.sort()));
    auto n = context.Int.constant("n");
    auto a = context.SizedArray.constant("a", integer);
    auto i = context.Int.constant("i");
    auto value = context.Int.constant("value");
    auto unused = context.Int.constant("unused");
    auto mixed = context.Int.constant("mixed");
    auto bound = context.Int.constant("bound");
    auto zero = context.Int.value("0")->expr();
    auto one = context.Int.value("1")->expr();
    auto two = context.Int.value("2")->expr();
    auto guard = context.And(context.eq(context.SizedArray.size(a), n),
                             context.eq(context.SizedArray.select(a, mixed, zero), mixed));
    auto initial = p.apply({n, context.SizedArray.store(a, i, value), i, value, unused, mixed, mixed});
    tapis::Assertion fact(tapis::CHCClause{{n, a, i, value, unused, mixed}, guard, {}, initial});

    // Reusing the same literal in every scalar position must not merge their roles.
    auto zeros = p.apply({zero, a, zero, zero, zero, zero, zero});
    tapis::Assertion reset(tapis::CHCClause{{a}, context.Bool.True(), {}, zeros});
    auto before = p.apply({n, a, i, value, unused, mixed, mixed});
    auto after = q.apply({value, context.add(bound, one), context.div(context.mul(two, n), two)});
    tapis::Assertion rule(
            tapis::CHCClause{{n, a, i, value, unused, mixed, bound}, context.lt(i, bound), {before}, after});
    tapis::ProblemPipeline pipeline(tapis::Problem(context, {p, q}, {rule, reset, fact}));
    pipeline.analyze(tapis::analysis::BucketAnalysis());
    const auto &predicates = pipeline.problem().predicates();
    Buckets expected{tapis::index_bucket,    tapis::ordinary_bucket, tapis::index_bucket,   tapis::data_bucket,
                     tapis::ordinary_bucket, tapis::mixed_bucket(5), tapis::mixed_bucket(6)};
    check(predicates[0].parameter_buckets() == expected, "Incorrect roles for array accesses or named bound");
    expected.push_back(tapis::index_bucket);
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

  void check_diagramization(tf::Context &source) {
    namespace qdt = tapis::HornICE::qdt;
    auto integer = source.Int.sort();
    auto array = source.SizedArray.sort(integer);
    auto symbol = source.UF.constant("arrays", {array, integer, integer}, source.Bool.sort());
    std::vector<tapis::ParameterInfo> info(3);
    info[0].name = "a";
    info[1].name = "n";
    info[1].is_unsigned = true;
    info[2].name = "value";
    tapis::Predicate predicate(symbol, info, tapis::PredicateKind::invariant);
    auto a = source.SizedArray.constant("a", integer);
    auto size = source.Int.constant("n");
    auto zero = source.Int.value("0")->expr();
    auto read = source.SizedArray.select(a, zero, zero);
    auto atom = predicate.apply({a, size, read});
    auto guard = source.eq(source.SizedArray.size(a), size);
    tapis::Assertion fact(tapis::CHCClause{{a, size}, guard, {}, atom});
    tapis::Problem problem(source, {predicate}, {fact});
    tapis::analysis::BucketAnalysis().run(problem);
    const auto &p = problem.predicates().front();
    const auto &n = p.parameters()[1];
    const auto &value = p.parameters()[2];
    qdt::QuantifierManager manager(problem, 1);
    check(manager.injected_accesses(&p).size() == 1 && manager.injected_accesses(&p).front()->quantifier == n,
          "Injected an access using an array value as an index");
    check(tapis::is_index_candidate(tapis::mixed_bucket(2)) && tapis::is_index_candidate(tapis::ordinary_bucket),
          "Lost potential index bounds");
    z3::context context;
    qdt::DiagramPipeline pipeline(context);
    pipeline.add(std::make_unique<qdt::UniversalDiagramization>(manager, true));
    pipeline.add(std::make_unique<qdt::ArrayEliminationDiagramization>());
    auto view = pipeline.project_views(problem).at(&p);
    auto first = manager.quantifiers(&p).front();
    check(view.dimensions == std::vector<tf::Expr>{n, value, p.length(0), first->quantifier, first->accessor},
          "Projected dimensions do not match sampled values");
    check(view.buckets == Buckets{tapis::index_bucket, tapis::data_bucket, tapis::index_bucket,
                                  tapis::index_quantifier_bucket, tapis::data_bucket},
          "Incorrect roles after array elimination");
    manager.increase(1);
    view = pipeline.project_views(problem).at(&p);
    check(view.buckets == Buckets{tapis::index_bucket, tapis::data_bucket, tapis::index_bucket,
                                  tapis::index_quantifier_bucket, tapis::data_bucket, tapis::index_quantifier_bucket,
                                  tapis::data_bucket},
          "Stale quantifier roles");
    check(p.parameter_buckets() == Buckets{tapis::ordinary_bucket, tapis::index_bucket, tapis::data_bucket},
          "Changed source buckets");
  }

  void check_domain_names(tf::Context &context) {
    namespace qdt = tapis::HornICE::qdt;
    using Domain = tapis::AttributeDomain;
    auto parse = [](std::string domains) {
      tapis::Options options;
      char tool[] = "tapis", flag[] = "--ice.learner.index_domains", file[] = "test.c";
      char *argv[] = {tool, flag, domains.data(), file};
      check(options.parse(4, argv), "Could not parse an attribute domain");
      return options.ice.learner.index_domains;
    };
    const std::pair<const char *, const char *> aliases[] = {
            {"emp", "empty"},      {"eq", "int.eq"},        {"ub", "int.le"},
            {"sub", "int.lt"},     {"int", "int.interval"}, {"db", "int.diff"},
            {"int+db", "int.dbm"}, {"int+oct", "int.oct"},  {"oct", "int.diff+int.same-sign"},
            {"octh", "int.octh"},  {"poly", "int.poly"},    {"ub+kmod0", "int.le+int.kmod0"}};
    for(auto [legacy, current]: aliases) {
      check(parse(legacy) == parse(current), "Changed the set of enumerators when renaming a domain");
    }
    check(parse("oct") != parse("int.oct"), "A pairwise octagon gained unary intervals");
    check(parse("int.interval+int.same-sign+int.diff") == parse("int.oct"), "Incorrect octagon expansion");
    expect_invalid([&] { parse("int.le+int.unknown"); });

    auto integer = context.Int.sort();
    tapis::Predicate p(context.UF.constant("pairs", {integer, integer}, context.Bool.sort()));
    tapis::HornICE::AttributeManager manager;
    auto same_sign = [&](const std::vector<tf::Expr> &terms) {
      return qdt::create_enumerator(Domain::SameSignBound, &p, terms, manager, context);
    };
    auto pairs = same_sign(p.parameters());
    pairs->enumerate();
    check(manager.attributes().at(&p).size() == 2, "Expected both same-sign bounds and no differences");
    check(same_sign({p.parameters()[0]})->has_terminated(), "A same-sign bound needs two terms");
  }

  void check_enumeration(tf::Context &source) {
    namespace qdt = tapis::HornICE::qdt;
    using Domain = tapis::AttributeDomain;
    auto integer = source.Int.sort();
    auto boolean = source.Bool.sort();
    auto symbol = source.UF.constant("enumeration", {integer, integer, integer, integer, boolean}, boolean);
    tapis::Predicate p(symbol, {}, tapis::PredicateKind::invariant);
    const auto &parameters = p.parameters();
    auto k = source.Int.constant("k");
    tapis::LearningView view{{parameters[0], k, parameters[1], parameters[2], parameters[3], parameters[4]},
                             {tapis::index_bucket, tapis::index_quantifier_bucket, tapis::data_bucket,
                              tapis::mixed_bucket(2), tapis::mixed_bucket(3), tapis::ordinary_bucket}};
    auto &options = tapis::get_options().ice.learner;
    auto saved = options;
    options.index_domains = {Domain::Equality, Domain::Kmod0};
    options.data_domains = {Domain::Equality, Domain::Octahedron};
    for(bool mix: {false, true}) {
      options.mix_data_indexes = mix;
      qdt::EnumerationTerms terms(view, source);
      tapis::HornICE::AttributeManager manager;
      qdt::EnumerationTerms::Enumerators indices, data;
      terms.create_enumerators(&p, manager, source, indices, data);
      bool modulo = false;
      for(const auto &enumerator: indices) {
        if(dynamic_cast<qdt::Kmod0Enumerator *>(enumerator.get())) {
          modulo = true;
          check(enumerator->terms() == std::vector<tf::Expr>{k}, "Modulo domain used a non-quantifier");
        } else if(!enumerator->has_terminated()) {
          enumerator->enumerate();
        }
      }
      auto equalities = manager.attributes().at(&p).size();
      check(modulo && equalities == (mix ? 10 : 1), "Incorrect cross-bucket comparisons");
      check(terms.data().size() == 1, "Mixing lost data placeholders");
      for(const auto &enumerator: data) {
        if(!enumerator->has_terminated()) { enumerator->enumerate(); }
      }
      check(manager.attributes().at(&p).size() == equalities + 1,
            "Expected only a Boolean attribute for a singleton data bucket");
    }
    options = saved;
  }

  void check_enumeration_order(tf::Context &context) {
    namespace qdt = tapis::HornICE::qdt;
    using Domain = tapis::AttributeDomain;
    auto integer = context.Int.sort();
    tapis::Predicate p(context.UF.constant("order", {integer, integer, integer}, context.Bool.sort()));
    auto x = p.parameters()[0], y = p.parameters()[1], z = p.parameters()[2];
    auto zero = context.Int.value("0")->expr();
    auto one = context.Int.value("1")->expr();
    auto minus_one = context.Int.value("-1")->expr();

    // Equal gains are resolved by insertion order. Inspect the seed and the first refinement together.
    auto batches = [&](Domain domain, const std::vector<tf::Expr> &terms, std::size_t seed, std::size_t total) {
      tapis::HornICE::AttributeManager manager(tapis::LearningViews{{&p, {}}});
      auto enumerator = qdt::create_enumerator(domain, &p, terms, manager, context);
      check(enumerator && !enumerator->has_terminated(), "Missing enumerator for a nonempty domain");
      enumerator->enumerate();
      const auto &attributes = manager.attributes().at(&p);
      check(attributes.size() == seed, "Unexpected number of seed attributes");
      check(enumerator->has_terminated() == (seed == total), "Unexpected domain exhaustion");
      if(!enumerator->has_terminated()) { enumerator->enumerate(); }
      check(attributes.size() == total, "Unexpected number of attributes after refinement");
      std::vector<tf::Expr> tests;
      for(auto attribute: attributes) { tests.push_back(attribute->constraint()); }
      return tests;
    };

    auto comparisons = batches(Domain::UpperBound, {x, y, z}, 6, 6);
    check(comparisons[0]->sy_equals(context.le(x, y)) && comparisons[1]->sy_equals(context.le(y, x)) &&
                  comparisons[2]->sy_equals(context.le(x, z)),
          "Changed comparison order");

    auto bounds = batches(Domain::Interval, {x}, 2, 6);
    check(bounds[0]->sy_equals(context.le(x, zero)) && bounds[1]->sy_equals(context.le(context.neg(x), zero)) &&
                  bounds[2]->sy_equals(context.le(x, minus_one)) && bounds[3]->sy_equals(context.le(x, one)),
          "Changed interval order");

    // Three pairs with four sign combinations each precede the eight signed triples.
    auto octahedra = batches(Domain::Octahedron, {x, y, z}, 20, 60);
    check(octahedra[0]->sy_equals(context.le(context.add(x, y), zero)) &&
                  octahedra[12]->sy_equals(context.le(context.add({x, y, z}), zero)) &&
                  octahedra[20]->sy_equals(context.le(context.add(x, y), minus_one)),
          "Changed octahedron order");

    auto polyhedra = batches(Domain::Polyhedra, {x, y}, 0, 18);
    auto lhs = context.add(context.mul(minus_one, x), context.mul(minus_one, y));
    check(polyhedra[0]->sy_equals(context.le(lhs, minus_one)) && polyhedra[1]->sy_equals(context.le(lhs, one)) &&
                  polyhedra[2]->sy_equals(context.le(lhs, zero)),
          "Changed polyhedral coefficient order");

    auto modulo = batches(Domain::Kmod0, {x, y}, 2, 4);
    auto two = context.Int.value("2")->expr(), three = context.Int.value("3")->expr();
    check(modulo[0]->sy_equals(context.eq(context.mod(x, two), zero)) &&
                  modulo[1]->sy_equals(context.eq(context.mod(y, two), zero)) &&
                  modulo[2]->sy_equals(context.eq(context.mod(x, three), zero)),
          "Changed divisor order");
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

} // namespace

int main() {
  tf::Context context;
  check_roles(context);
  check_scopes(context);
  check_sized_arrays(context);
  check_projection(context);
  check_diagramization(context);
  check_domain_names(context);
  check_enumeration(context);
  check_enumeration_order(context);
}
