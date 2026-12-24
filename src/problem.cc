//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/problem.hh"

#include <algorithm>
#include <stdexcept>
#include <unordered_set>
#include <utility>
#include "variables.hh"

namespace tapis {

  namespace tf = termface::core;

  //*-- Predicate
  Predicate::Predicate(tf::Expr symbol, std::vector<ParameterInfo> info, PredicateKind kind)
      : _symbol(std::move(symbol)), _kind(kind), _info(std::move(info)) {
    if(!_symbol || !_symbol->is_constant()) { throw std::invalid_argument("Expected a predicate symbol"); }

    auto &context = _symbol->context();
    auto function = std::dynamic_pointer_cast<tf::UFSort>(_symbol->sort());
    if(function && function->range()->is_bool()) {
      for(const auto &sort: function->domain()) {
        auto i = _parameters.size();
        if(i < _info.size() && !_info[i].name.empty()) {
          _parameters.push_back(context.constant(_info[i].name + "@0", sort));
        } else {
          _parameters.push_back(context.fresh_constant("!arg", sort));
        }
      }
    } else if(!_symbol->sort()->is_bool()) {
      throw std::invalid_argument("Expected a Boolean predicate");
    }

    if(_info.empty()) { _info.resize(_parameters.size()); }
    if(_info.size() != _parameters.size()) {
      throw std::invalid_argument("Expected one annotation per predicate parameter");
    }
    _parameter_buckets.assign(_parameters.size(), ordinary_bucket);
    _view = {_parameters, _parameter_buckets};
    // Lengths are scalar learning dimensions, never additional arguments.
    _lengths.resize(_parameters.size());
    for(std::size_t i = 0; i < _parameters.size(); ++i) {
      if(_parameters[i]->sort()->is_sized_array()) {
        _lengths[i] = context.SizedArray.size(_parameters[i]);
        _view.dimensions.push_back(_lengths[i]);
        _view.buckets.emplace_back(index_bucket);
      }
    }
  }

  const std::string &Predicate::name() const { return std::static_pointer_cast<tf::Constant>(_symbol)->name(); }

  Predicate Predicate::fresh_copy(const std::string &prefix) const {
    auto result = *this;
    result._symbol = _symbol->context().fresh_constant(prefix, _symbol->sort());
    return result;
  }

  tf::Expr Predicate::apply(std::vector<tf::Expr> arguments) const {
    if(arguments.size() != _parameters.size()) {
      throw std::invalid_argument("Wrong number of arguments for " + name());
    }
    if(arguments.empty()) { return _symbol; }
    for(const auto &argument: arguments) {
      if(!argument || &argument->context() != &_symbol->context()) {
        throw std::invalid_argument("Invalid argument for " + name());
      }
    }
    return _symbol->context().apply(_symbol, std::move(arguments));
  }

  tf::Expr Predicate::instantiate(const tf::Expr &body, const tf::Expr &atom) const {
    const auto &arguments = arguments_of(atom);
    if(arguments.size() != _parameters.size()) {
      throw std::invalid_argument("Wrong number of arguments for " + name());
    }
    if(arguments.empty() || body->is_literal()) return body;
    std::unordered_map<tf::Expr, tf::Expr> substitution;
    for(std::size_t i = 0; i < arguments.size(); ++i) { substitution.emplace(_parameters[i], arguments[i]); }
    return _symbol->context().substitute_free_constants(body, std::move(substitution));
  }

  bool Predicate::accepts_definition(const tf::Expr &body) const {
    if(!body || !body->sort()->is_bool() || &body->context() != &_symbol->context()) return false;
    for(const auto &variable: symbols::free_variables(body)) {
      if(std::find(_parameters.begin(), _parameters.end(), variable) == _parameters.end()) return false;
    }
    return true;
  }

  void Predicate::set_parameter_buckets(std::vector<BucketId> buckets) {
    if(buckets.size() != _parameters.size()) {
      throw std::invalid_argument("Expected one bucket per predicate parameter");
    }
    _parameter_buckets = std::move(buckets);
    // A projected view can reorder parameters and introduce its own dimensions.
    set_view(std::move(_view));
  }

  void Predicate::set_view(View view) {
    if(view.buckets.empty()) { view.buckets.assign(view.dimensions.size(), ordinary_bucket); }
    if(view.buckets.size() != view.dimensions.size()) {
      throw std::invalid_argument("Expected one bucket per learning dimension");
    }
    for(const auto &dimension: view.dimensions) {
      if(!dimension || &dimension->context() != &_symbol->context()) {
        throw std::invalid_argument("Invalid learning dimension");
      }
    }
    for(std::size_t i = 0; i < view.dimensions.size(); ++i) {
      auto parameter = std::find(_parameters.begin(), _parameters.end(), view.dimensions[i]);
      if(parameter != _parameters.end()) {
        view.buckets[i] = _parameter_buckets[parameter - _parameters.begin()];
      } else if(std::find(_lengths.begin(), _lengths.end(), view.dimensions[i]) != _lengths.end()) {
        view.buckets[i] = index_bucket;
      }
    }
    _view = std::move(view);
  }

  const std::vector<tf::Expr> &arguments_of(const tf::Expr &atom) {
    static const std::vector<tf::Expr> empty;
    auto application = std::dynamic_pointer_cast<tf::UFAppExpr>(atom);
    return application ? application->arguments() : empty;
  }

  //*-- CHCClause
  bool CHCClause::is_query() const { return head->sy_equals(head->context().Bool.False()); }

  tf::Expr CHCClause::formula() const {
    if(!guard || !head || !guard->sort()->is_bool() || !head->sort()->is_bool()) {
      throw std::invalid_argument("Expected a Boolean guard and head");
    }
    auto &context = guard->context();
    if(&head->context() != &context) { throw std::invalid_argument("Clause head belongs to a different context"); }
    for(const auto &variable: variables) {
      if(!variable || &variable->context() != &context || !variable->is_constant()) {
        throw std::invalid_argument("Invalid clause variable");
      }
    }
    for(const auto &atom: body) {
      if(!atom || &atom->context() != &context || !atom->sort()->is_bool()) {
        throw std::invalid_argument("Invalid clause body");
      }
    }

    auto antecedent = guard;
    if(!body.empty() && !guard->sy_equals(context.Bool.False())) {
      auto terms = body;
      auto conjunction = std::dynamic_pointer_cast<tf::OpAppExpr>(guard);
      if(conjunction && conjunction->$operator() == context.Bool.operators.And.get()) {
        terms.insert(terms.end(), conjunction->arguments().begin(), conjunction->arguments().end());
      } else if(!guard->sy_equals(context.Bool.True())) {
        terms.push_back(guard);
      }
      antecedent = context.And(std::move(terms));
    }
    auto implication = context.implies(antecedent, head);
    return variables.empty() ? implication : context.forall(variables, implication);
  }

  //*-- Assertion
  Assertion::Assertion(tf::Expr formula) : _formula(std::move(formula)) {
    if(!_formula || !_formula->sort()->is_bool()) { throw std::invalid_argument("Expected a Boolean assertion"); }
  }

  Assertion::Assertion(CHCClause clause) : _formula(clause.formula()), _chc(std::move(clause)) {}

  //*-- Problem
  Problem::Problem(tf::Context &context, std::vector<Predicate> predicates, std::vector<Assertion> assertions,
                   ArgumentSignedness signedness)
      : _context(&context), _predicates(std::move(predicates)), _assertions(std::move(assertions)),
        _signedness(std::move(signedness)) {
    std::unordered_set<std::string> names;
    for(std::size_t i = 0; i < _predicates.size(); ++i) {
      const auto &predicate = _predicates[i];
      if(&predicate.symbol()->context() != _context || !names.insert(predicate.name()).second) {
        throw std::invalid_argument("Invalid or duplicate predicate " + predicate.name());
      }
      _positions.emplace(predicate.symbol(), i);
    }

    for(const auto &[atom, flags]: _signedness) {
      if(flags.size() != predicate_of(atom).parameters().size()) {
        throw std::invalid_argument("Expected one signedness flag per argument");
      }
    }
    for(const auto &assertion: _assertions) {
      if(&assertion.formula()->context() != _context) {
        throw std::invalid_argument("Assertion belongs to a different context");
      }
      if(const auto &clause = assertion.chc()) {
        // After universal closure only the declared predicate symbols are free.
        for(const auto &symbol: symbols::free_variables(assertion.formula())) {
          if(!find_predicate(symbol)) {
            throw std::invalid_argument("Unbound symbol in CHC: " + context.to_string(symbol));
          }
        }
        for(const auto &atom: clause->body) { predicate_of(atom); }
        if(!clause->is_query()) { predicate_of(clause->head); }
      }
    }
  }

  const Predicate &Problem::predicate_of(const tf::Expr &atom) const {
    auto application = std::dynamic_pointer_cast<tf::UFAppExpr>(atom);
    auto predicate = find_predicate(application ? application->uf() : atom);
    if(!predicate || !atom->sort()->is_bool()) {
      throw std::invalid_argument("Expected a declared predicate application");
    }
    return *predicate;
  }

  bool Problem::is_unsigned_argument(const tf::Expr &atom, std::size_t position) const {
    auto it = _signedness.find(atom);
    if(it != _signedness.end()) { return it->second.at(position); }
    return predicate_of(atom).parameter_info(position).is_unsigned;
  }

  void Problem::set_preanalysis(Preanalysis result) {
    if(result.invariants.size() != _predicates.size()) {
      throw std::invalid_argument("Expected one invariant per predicate");
    }
    if(result.strengthened && !result.certified) {
      throw std::invalid_argument("Only certified invariants can strengthen a problem");
    }
    for(const auto &[symbol, invariant]: result.invariants) {
      auto predicate = find_predicate(symbol);
      if(!predicate || !predicate->accepts_definition(invariant)) {
        throw std::invalid_argument("Invalid preanalysis invariant");
      }
    }
    _preanalysis = std::move(result);
  }

  void Problem::set_parameter_buckets(const tf::Expr &symbol, std::vector<BucketId> buckets) {
    _predicates.at(_positions.at(symbol)).set_parameter_buckets(std::move(buckets));
  }

  const Predicate *Problem::find_predicate(const tf::Expr &symbol) const {
    auto it = _positions.find(symbol);
    return it == _positions.end() ? nullptr : &_predicates.at(it->second);
  }

  tf::Expr instantiate(const Problem &problem, const Solution &solution, const tf::Expr &atom) {
    const auto &predicate = problem.predicate_of(atom);
    return predicate.instantiate(solution.at(predicate.symbol()), atom);
  }

} // namespace tapis
