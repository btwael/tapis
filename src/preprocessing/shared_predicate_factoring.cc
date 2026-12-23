//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/preprocessing/shared_predicate_factoring.hh"

#include "tapis/analysis/stable_parameters.hh"
#include "signatures.hh"

namespace tapis::preprocessing {

  namespace tf = termface::core;

  namespace {

    Predicate shared_predicate(const Problem &problem, const analysis::StableParameterGroup &group,
                               std::unordered_set<std::string> &names) {
      auto &context = problem.context();
      const auto &first = group.predicates.front();
      const auto &source = *problem.find_predicate(first.symbol);
      std::vector<tf::Sort> domain;
      std::vector<ParameterInfo> annotations;
      std::vector<BucketId> buckets;
      for(std::size_t i = 0; i < first.positions.size(); ++i) {
        auto position = first.positions[i];
        domain.push_back(source.parameters()[position]->sort());
        auto &info = annotations.emplace_back(source.parameter_info(position));
        auto &role = buckets.emplace_back(ordinary_bucket);
        for(const auto &mapping: group.predicates) {
          const auto &predicate = *problem.find_predicate(mapping.symbol);
          const auto &other = predicate.parameter_info(mapping.positions[i]);
          // A shared position is hidden only if every contributing parameter is hidden.
          info.is_shadow &= other.is_shadow;
          info.is_unsigned &= other.is_unsigned;
          info.is_data |= other.is_data;
          signatures::combine(role, predicate.parameter_buckets()[mapping.positions[i]], i);
        }
      }
      auto sort = context.UF.sort(std::move(domain), context.Bool.sort());
      tf::Expr symbol;
      do {
        symbol = context.fresh_constant("!shared", sort);
      } while(!names.insert(std::static_pointer_cast<tf::Constant>(symbol)->name()).second);
      Predicate predicate(symbol, std::move(annotations));
      predicate.set_parameter_buckets(std::move(buckets));
      return predicate;
    }

  } // namespace

  //*-- SharedPredicateFactoring
  Problem SharedPredicateFactoring::transform(const Problem &problem) {
    _factors.clear();
    _shared.clear();
    auto groups = analysis::stable_parameters(problem);
    if(groups.empty()) return problem;

    // The original symbol serves as the full-arity residual. This preserves
    // canonical parameters, call-site signedness and summary annotations.
    auto predicates = problem.predicates();
    std::unordered_set<std::string> names;
    for(const auto &predicate: predicates) names.insert(predicate.name());
    for(std::size_t i = 0; i < groups.size(); ++i) {
      _shared.push_back(shared_predicate(problem, groups[i], names));
      predicates.push_back(_shared.back());
      for(const auto &mapping: groups[i].predicates) {
        auto source = problem.find_predicate(mapping.symbol);
        _factors.emplace(mapping.symbol, Factor{*source, mapping.positions, i});
      }
    }

    auto signedness = problem.argument_signedness();
    auto shared_atom = [&](const tf::Expr &atom, const Factor &factor) {
      const auto &shared = _shared[factor.group];
      auto projected = signatures::project_atom(atom, shared, factor.positions);
      signatures::record(problem, atom, projected, shared, factor.positions, signedness);
      return projected;
    };

    std::vector<Assertion> assertions;
    for(std::size_t i = 0; i < problem.assertions().size(); ++i) {
      const auto &source = *problem.assertions()[i].chc();
      auto clause = source;
      clause.body.clear();
      for(const auto &atom: source.body) {
        auto entry = _factors.find(problem.predicate_of(atom).symbol());
        if(entry != _factors.end()) clause.body.push_back(shared_atom(atom, entry->second));
        clause.body.push_back(atom);
      }
      // Establish the shared relation at every entry. Only omit the extra
      // obligation if a single premise carries the entire tuple unchanged.
      if(!clause.is_query()) {
        auto entry = _factors.find(problem.predicate_of(source.head).symbol());
        if(entry != _factors.end()) {
          const auto &preserved = groups[entry->second.group].preserved_clauses;
          if(!std::binary_search(preserved.begin(), preserved.end(), i)) {
            auto shared = clause;
            shared.head = shared_atom(source.head, entry->second);
            assertions.emplace_back(std::move(shared));
          }
        }
      }
      if(clause.body.size() == source.body.size()) {
        assertions.push_back(problem.assertions()[i]);
      } else {
        assertions.emplace_back(std::move(clause));
      }
    }
    // A changed system needs new invariant analysis before strengthening.
    return Problem(problem.context(), std::move(predicates), std::move(assertions), std::move(signedness));
  }

  Solution SharedPredicateFactoring::lift(Solution solution) const {
    // The shared relation may itself quantify over array indices. Instantiate
    // it capture-free, then conjoin it with each original predicate's residual.
    for(const auto &[symbol, factor]: _factors) {
      auto &context = symbol->context();
      const auto &shared = _shared[factor.group];
      signatures::Substitution parameters;
      for(std::size_t i = 0; i < factor.positions.size(); ++i) {
        parameters.emplace(shared.parameters()[i], factor.source.parameters()[factor.positions[i]]);
      }
      auto body = context.substitute_free_constants(solution.at(shared.symbol()), std::move(parameters));
      auto &residual = solution.at(symbol);
      residual = context.simplify(context.And(body, residual));
    }
    for(const auto &predicate: _shared) solution.erase(predicate.symbol());
    return solution;
  }

} // namespace tapis::preprocessing
