//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/hcvc_to_problem.hh"

#include <algorithm>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include "hcvc/clause/set.hh"
#include "hcvc/logic/termface.hh"
#include "hcvc/program/variable.hh"
#include "tapis/analysis/buckets.hh"
#include "tapis/engines/buckets.hh"
#include "tapis/pass.hh"
#include "tapis/problem_io.hh"

namespace tapis {

  namespace tf = termface::core;

  namespace {

    PredicateKind predicate_kind(hcvc::PredicateKind kind) {
      switch(kind) {
        case hcvc::PredicateKind::invariant: return PredicateKind::invariant;
        case hcvc::PredicateKind::precondition: return PredicateKind::precondition;
        case hcvc::PredicateKind::summary: return PredicateKind::summary;
      }
      throw std::invalid_argument("Unknown HCVC predicate kind");
    }

    Predicate translate_predicate(const hcvc::Predicate &source, tf::Context &context) {
      hcvc::Termface encoder(context);
      const auto &parameters = source.parameters();
      std::vector<tf::Sort> domain;
      std::vector<ParameterInfo> info;
      for(auto variable: parameters) {
        auto type = variable->type();
        domain.push_back(encoder.sort(type));
        ParameterInfo parameter;
        parameter.name = variable->name();
        parameter.is_shadow = variable->is_shadow();
        parameter.is_data = variable->is_data();
        if(auto integer = dynamic_cast<const hcvc::IntType *>(type)) {
          parameter.is_unsigned = integer->signedness() == hcvc::Signedness::Unsigned;
        }
        if(type->is_array()) {
          auto size = std::find(parameters.begin(), parameters.end(), variable->size_variable());
          if(size == parameters.end()) {
            throw std::invalid_argument("Missing length for " + parameter.name + " in " + source.name());
          }
          parameter.size_parameter = size - parameters.begin();
        }
        info.push_back(std::move(parameter));
      }
      auto symbol = domain.empty() ? context.Bool.constant(source.name())
                                   : context.UF.constant(source.name(), std::move(domain), context.Bool.sort());
      return Predicate(std::move(symbol), std::move(info), predicate_kind(source.kind()));
    }

  }

  using PredicatePositions = std::unordered_map<const hcvc::Predicate *, std::size_t>;

  static Problem translate(const hcvc::ClauseSet &clauses, tf::Context &context, PredicatePositions &positions) {
    std::vector<Predicate> predicates;
    for(auto source: clauses.predicates()) {
      positions.emplace(source, predicates.size());
      predicates.push_back(translate_predicate(*source, context));
    }

    std::vector<Assertion> assertions;
    for(auto source: clauses.to_set()) {
      // SSA names are local to a clause. Predicate declarations are shared.
      hcvc::Termface encoder(context, hcvc::Termface::BinderNames::source);
      auto atom = [&](const hcvc::Expr &expression) {
        auto application = std::static_pointer_cast<hcvc::PredicateApplication>(expression);
        std::vector<tf::Expr> arguments;
        for(const auto &argument: application->arguments()) {
          arguments.push_back(encoder.encode(argument));
        }
        return predicates.at(positions.at(application->predicate())).apply(std::move(arguments));
      };

      CHCClause clause;
      clause.guard = encoder.encode(source->phi_expr());
      for(const auto &application: source->antecedent_preds()) {
        clause.body.push_back(atom(application));
      }
      clause.head = source->consequent() ? atom(*source->consequent()) : context.Bool.False();
      clause.variables = encoder.free_constants();
      assertions.emplace_back(std::move(clause));
    }
    return Problem(context, std::move(predicates), std::move(assertions));
  }

  //*-- to_problem()
  Problem to_problem(const hcvc::ClauseSet &clauses, tf::Context &context) {
    PredicatePositions positions;
    return translate(clauses, context, positions);
  }

  //*-- infer_buckets()
  ParameterBuckets infer_buckets(const hcvc::ClauseSet &clauses) {
    tf::Context context;
    PredicatePositions positions;
    auto problem = translate(clauses, context, positions);
    analysis::BucketAnalysis().run(problem);
    ParameterBuckets buckets;
    for(const auto &[predicate, position]: positions) {
      buckets.emplace(predicate, problem.predicates().at(position).parameter_buckets());
    }
    return buckets;
  }

  void write_smtlib(const hcvc::ClauseSet &clauses, std::ostream &out) {
    tf::Context context;
    write_smtlib(to_problem(clauses, context), out);
  }

  void print_problem_info(const hcvc::ClauseSet &clauses, std::ostream &out) {
    tf::Context context;
    ProblemPipeline pipeline(to_problem(clauses, context));
    pipeline.analyze(ProblemAnalysis());
    pipeline.analyze(analysis::BucketAnalysis());
    print_problem_info(pipeline.problem(), out);
  }

}
