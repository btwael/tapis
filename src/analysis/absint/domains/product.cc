//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/analysis/absint/domains/product.hh"

#include <stdexcept>

namespace tapis::analysis::absint {

  namespace tf = termface::core;

  struct ProductDomain::Implementation {
    std::vector<std::unique_ptr<AbstractDomain>> domains;
    // Retain the component domains for as long as any product value uses them.
    explicit Implementation(std::vector<std::unique_ptr<AbstractDomain>> domains) : domains(std::move(domains)) {}
  };

  struct ProductDomain::State: public AbstractValue {
    std::shared_ptr<Implementation> owner;
    Variables variables;
    std::vector<Value> components; // An empty vector represents product bottom.
    // Release component values before their owning domains.
    State(std::shared_ptr<Implementation> owner, Variables variables, std::vector<Value> components = {})
        : owner(std::move(owner)), variables(std::move(variables)), components(std::move(components)) {}
  };

  //*-- ProductDomain
  ProductDomain::ProductDomain(std::vector<std::unique_ptr<AbstractDomain>> domains, tf::Context &context)
      : _implementation(std::make_shared<Implementation>(std::move(domains))), _context(context) {
    if(_implementation->domains.empty()) { throw std::invalid_argument("product domain requires a component"); }
    for(const auto &domain: _implementation->domains) {
      if(!domain) { throw std::invalid_argument("product domain component is null"); }
    }
  }

  ProductDomain::~ProductDomain() = default;

  Variables ProductDomain::select(const Variables &variables) const {
    Variables result;
    for(const auto &domain: _implementation->domains) {
      auto selected = domain->select(variables);
      result.insert(selected.begin(), selected.end());
    }
    return result;
  }

  const ProductDomain::State &ProductDomain::_get(const AbstractValue &value) const {
    auto state = dynamic_cast<const State *>(&value);
    if(!state || state->owner != _implementation) { throw std::invalid_argument("incompatible product domain value"); }
    return *state;
  }

  void ProductDomain::_compatible(const State &left, const State &right) const {
    if(left.variables != right.variables) { throw std::invalid_argument("incompatible product dimensions"); }
  }

  AbstractDomain::Value ProductDomain::_make(const Variables &variables, std::vector<Value> components) const {
    for(std::size_t i = 0; i < components.size(); ++i) {
      if(_implementation->domains.at(i)->is_bottom(*components.at(i))) { return bottom(variables); }
    }
    return std::make_unique<State>(_implementation, variables, std::move(components));
  }

  AbstractDomain::Value ProductDomain::bottom(const Variables &variables) const {
    return std::make_unique<State>(_implementation, variables);
  }

  bool ProductDomain::is_bottom(const AbstractValue &value) const { return _get(value).components.empty(); }

  AbstractDomain::Value ProductDomain::abstract_formula(const tf::Expr &formula,
                                                        const Variables &variables) const {
    std::vector<Value> components;
    for(const auto &domain: _implementation->domains) {
      components.push_back(domain->abstract_formula(formula, variables));
    }
    return _make(variables, std::move(components));
  }

  AbstractDomain::Value ProductDomain::meet(const AbstractValue &left, const AbstractValue &right) const {
    const auto &first = _get(left);
    const auto &second = _get(right);
    _compatible(first, second);
    if(first.components.empty() || second.components.empty()) { return bottom(first.variables); }
    std::vector<Value> components;
    for(std::size_t i = 0; i < first.components.size(); ++i) {
      components.push_back(_implementation->domains.at(i)->meet(*first.components.at(i), *second.components.at(i)));
    }
    return _make(first.variables, std::move(components));
  }

  AbstractDomain::Value ProductDomain::join(const AbstractValue &left, const AbstractValue &right) const {
    const auto &first = _get(left);
    const auto &second = _get(right);
    _compatible(first, second);
    if(first.components.empty()) { return project(right, second.variables); }
    if(second.components.empty()) { return project(left, first.variables); }
    std::vector<Value> components;
    for(std::size_t i = 0; i < first.components.size(); ++i) {
      components.push_back(_implementation->domains.at(i)->join(*first.components.at(i), *second.components.at(i)));
    }
    return _make(first.variables, std::move(components));
  }

  AbstractDomain::Value ProductDomain::widen(const AbstractValue &previous, const AbstractValue &next) const {
    const auto &first = _get(previous);
    const auto &second = _get(next);
    _compatible(first, second);
    if(first.components.empty()) { return project(next, second.variables); }
    if(second.components.empty()) { return project(previous, first.variables); }
    std::vector<Value> components;
    for(std::size_t i = 0; i < first.components.size(); ++i) {
      components.push_back(_implementation->domains.at(i)->widen(*first.components.at(i), *second.components.at(i)));
    }
    return _make(first.variables, std::move(components));
  }

  bool ProductDomain::leq(const AbstractValue &left, const AbstractValue &right) const {
    const auto &first = _get(left);
    const auto &second = _get(right);
    _compatible(first, second);
    if(first.components.empty()) { return true; }
    if(second.components.empty()) { return false; }
    for(std::size_t i = 0; i < first.components.size(); ++i) {
      if(!_implementation->domains.at(i)->leq(*first.components.at(i), *second.components.at(i))) { return false; }
    }
    return true;
  }

  AbstractDomain::Value ProductDomain::rename(const AbstractValue &value, const Renaming &renaming) const {
    const auto &state = _get(value);
    std::vector<tf::Expr> variables;
    for(const auto &variable: state.variables) {
      auto found = renaming.find(variable);
      auto target = found == renaming.end() ? variable : found->second;
      if(!target->is_constant() || !target->sort()->equals(variable->sort())) {
        throw std::invalid_argument("product renaming requires variables of the same sort");
      }
      variables.push_back(std::move(target));
    }
    Variables view(variables.begin(), variables.end());
    if(view.size() != variables.size()) { throw std::invalid_argument("product renaming is not injective"); }
    if(state.components.empty()) { return bottom(view); }
    std::vector<Value> components;
    for(std::size_t i = 0; i < state.components.size(); ++i) {
      components.push_back(_implementation->domains.at(i)->rename(*state.components.at(i), renaming));
    }
    return _make(view, std::move(components));
  }

  AbstractDomain::Value ProductDomain::project(const AbstractValue &value, const Variables &variables) const {
    const auto &state = _get(value);
    if(state.components.empty()) { return bottom(variables); }
    std::vector<Value> components;
    for(std::size_t i = 0; i < state.components.size(); ++i) {
      components.push_back(_implementation->domains.at(i)->project(*state.components.at(i), variables));
    }
    return _make(variables, std::move(components));
  }

  AbstractDomain::Formula ProductDomain::to_formula(const AbstractValue &value) const {
    const auto &state = _get(value);
    if(state.components.empty()) { return {_context.Bool.False(), true}; }
    std::vector<tf::Expr> formulas;
    bool exact = true;
    for(std::size_t i = 0; i < state.components.size(); ++i) {
      auto exported = _implementation->domains.at(i)->to_formula(*state.components.at(i));
      formulas.push_back(std::move(exported.formula));
      exact &= exported.exact;
    }
    return {_context.eval(_context.And(std::move(formulas))), exact};
  }

}
