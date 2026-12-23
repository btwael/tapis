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

  //*-- to_problem()
  Problem to_problem(const hcvc::ClauseSet &clauses, tf::Context &context) {
    std::unordered_map<const hcvc::Predicate *, std::size_t> positions;
    Problem::ArgumentSignedness signedness;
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
        const auto &predicate = predicates.at(positions.at(application->predicate()));
        std::vector<tf::Expr> arguments;
        std::vector<bool> flags;
        bool differs = false;
        for(const auto &argument: application->arguments()) {
          auto type = dynamic_cast<const hcvc::IntType *>(argument->type());
          bool is_unsigned = type && type->signedness() == hcvc::Signedness::Unsigned;
          differs |= is_unsigned != predicate.parameter_info(arguments.size()).is_unsigned;
          flags.push_back(is_unsigned);
          arguments.push_back(encoder.encode(argument));
        }
        auto result = predicate.apply(std::move(arguments));
        if(differs) {
          signedness.emplace(result, std::move(flags));
        }
        return result;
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
    return Problem(context, std::move(predicates), std::move(assertions), std::move(signedness));
  }

}
