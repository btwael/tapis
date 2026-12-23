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

    using Encoder = hcvc::Termface;

    //*-- Signature
    /// Retain source scalars, including named bounds. Only synthetic lengths
    /// disappear from the predicate signature.
    struct Signature {
      std::size_t position;
      std::vector<std::size_t> retained;
      std::vector<std::pair<std::size_t, std::size_t>> arrays;
    };

    Predicate translate_predicate(const hcvc::Predicate &source, tf::Context &context, Signature &signature) {
      Encoder encoder(context, Encoder::BinderNames::source, Encoder::Arrays::sized);
      const auto &parameters = source.parameters();
      std::vector<bool> omitted(parameters.size());
      for(std::size_t i = 0; i < parameters.size(); ++i) {
        auto variable = parameters[i];
        if(!variable->type()->is_array()) {
          continue;
        }
        auto size = std::find(parameters.begin(), parameters.end(), variable->size_variable());
        if(size == parameters.end()) {
          throw std::invalid_argument("Missing length for " + variable->name() + " in " + source.name());
        }
        auto j = size - parameters.begin();
        signature.arrays.emplace_back(i, j);
        omitted[j] = (*size)->is_shadow();
      }

      std::vector<tf::Sort> domain;
      std::vector<ParameterInfo> info;
      for(std::size_t i = 0; i < parameters.size(); ++i) {
        if(omitted[i]) {
          continue;
        }
        signature.retained.push_back(i);
        auto variable = parameters[i];
        domain.push_back(encoder.sort(variable->type()));
        auto &parameter = info.emplace_back();
        parameter.name = variable->name();
        parameter.is_shadow = variable->is_shadow();
        parameter.is_data = variable->is_data();
        if(auto integer = dynamic_cast<const hcvc::IntType *>(variable->type())) {
          parameter.is_unsigned = integer->signedness() == hcvc::Signedness::Unsigned;
        }
      }
      auto symbol = domain.empty() ? context.Bool.constant(source.name())
                                   : context.UF.constant(source.name(), std::move(domain), context.Bool.sort());
      return Predicate(std::move(symbol), std::move(info), predicate_kind(source.kind()));
    }

    //*-- ArrayLengths
    /// Relate all SSA versions of each array to its declaration-time bound.
    /// A shared bound does not identify the arrays themselves.
    class ArrayLengths {
    public:
      explicit ArrayLengths(tf::Context &context)
          : _context(context) {}

      //*- methods

      void bind(const tf::Expr &array, const tf::Expr &length, bool synthetic) {
        auto [it, inserted] = _lengths.try_emplace(array, length);
        if(!inserted && length == it->second) {
          return;
        }
        auto size = _context.SizedArray.size(array);
        if(synthetic && _aliases.try_emplace(length, size).second) {
          return;
        }
        _constraints.push_back(_context.eq(size, length));
      }

      void bind_locals(Encoder &encoder, hcvc::Context &source) {
        for(const auto &variable: encoder.free_arrays()) {
          auto array = encoder.encode(variable);
          auto size = variable->variable()->size_variable();
          if(size && !_lengths.contains(array)) {
            // The frontend snapshots mutable bounds into immutable size variables.
            auto length = hcvc::VariableConstant::create(size, 0, source);
            bind(array, encoder.encode(length), size->is_shadow());
          }
        }
      }

      tf::Expr rewrite(const tf::Expr &term) const {
        return _aliases.empty() ? term : _context.substitute_free_constants(term, _aliases);
      }

      void finish(CHCClause &clause, const Encoder &encoder) {
        if(!_constraints.empty()) {
          if(!clause.guard->sy_equals(_context.Bool.True())) {
            _constraints.push_back(clause.guard);
          }
          clause.guard = _constraints.size() == 1 ? _constraints.front() : _context.And(std::move(_constraints));
        }
        clause.guard = rewrite(clause.guard);
        for(const auto &variable: encoder.free_constants()) {
          if(!_aliases.contains(variable)) {
            clause.variables.push_back(variable);
          }
        }
      }

    private:
      tf::Context &_context;
      std::unordered_map<tf::Expr, tf::Expr> _lengths, _aliases;
      std::vector<tf::Expr> _constraints;
    };

  }

  //*-- to_problem()
  Problem to_problem(const hcvc::ClauseSet &clauses, tf::Context &context) {
    std::unordered_map<const hcvc::Predicate *, Signature> signatures;
    Problem::ArgumentSignedness signedness;
    std::vector<Predicate> predicates;
    for(auto source: clauses.predicates()) {
      auto &signature = signatures[source];
      signature.position = predicates.size();
      predicates.push_back(translate_predicate(*source, context, signature));
    }

    std::vector<Assertion> assertions;
    for(auto source: clauses.to_set()) {
      Encoder encoder(context, Encoder::BinderNames::source, Encoder::Arrays::sized);
      ArrayLengths lengths(context);
      CHCClause clause;
      clause.guard = encoder.encode(source->phi_expr());

      // Collect all bindings first. A size may also occur in a scalar argument
      // of an earlier atom, including in mutually recursive clauses.
      std::unordered_map<const hcvc::PredicateApplication *, std::vector<tf::Expr>> encoded;
      auto collect = [&](const hcvc::Expr &expression) {
        auto app = std::static_pointer_cast<hcvc::PredicateApplication>(expression);
        auto [entry, inserted] = encoded.try_emplace(app.get());
        if(!inserted) {
          return;
        }
        auto &arguments = entry->second;
        for(const auto &argument: app->arguments()) {
          arguments.push_back(encoder.encode(argument));
        }
        for(auto [i, j]: signatures.at(app->predicate()).arrays) {
          auto bound = std::dynamic_pointer_cast<hcvc::VariableConstant>(app->arguments()[j]);
          lengths.bind(arguments[i], arguments[j], bound && bound->variable()->is_shadow());
        }
      };
      for(const auto &application: source->antecedent_preds()) {
        collect(application);
      }
      if(source->consequent()) {
        collect(*source->consequent());
      }
      lengths.bind_locals(encoder, source->context());

      auto atom = [&](const hcvc::Expr &expression) {
        auto application = std::static_pointer_cast<hcvc::PredicateApplication>(expression);
        const auto &signature = signatures.at(application->predicate());
        const auto &predicate = predicates.at(signature.position);
        std::vector<tf::Expr> arguments;
        std::vector<bool> flags;
        bool differs = false;
        for(auto position: signature.retained) {
          const auto &argument = application->arguments().at(position);
          auto type = dynamic_cast<const hcvc::IntType *>(argument->type());
          bool is_unsigned = type && type->signedness() == hcvc::Signedness::Unsigned;
          differs |= is_unsigned != predicate.parameter_info(arguments.size()).is_unsigned;
          flags.push_back(is_unsigned);
          arguments.push_back(lengths.rewrite(encoded.at(application.get()).at(position)));
        }
        auto result = predicate.apply(std::move(arguments));
        if(differs) {
          signedness.emplace(result, std::move(flags));
        }
        return result;
      };

      for(const auto &application: source->antecedent_preds()) {
        clause.body.push_back(atom(application));
      }
      clause.head = source->consequent() ? atom(*source->consequent()) : context.Bool.False();
      lengths.finish(clause, encoder);
      assertions.emplace_back(std::move(clause));
    }
    return Problem(context, std::move(predicates), std::move(assertions), std::move(signedness));
  }

}
