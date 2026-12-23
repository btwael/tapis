//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/analysis/absint/domains/bool_equality.hh"

#include <map>
#include <optional>
#include <stdexcept>
#include <tuple>

namespace tapis::analysis::absint {

  namespace tf = termface::core;

  struct BoolEqualityDomain::State: public AbstractValue {
    std::shared_ptr<const Identity> owner;
    std::vector<tf::Expr> variables{nullptr}; // Dimension zero represents Boolean false.
    std::unordered_map<tf::Expr, std::size_t> indices;
    std::vector<std::size_t> parents{0};
    std::vector<unsigned> ranks{0};
    std::vector<bool> parity{false};
    bool empty;

    // Initialize independent Boolean dimensions and the distinguished false dimension.
    State(std::shared_ptr<const Identity> owner, const Variables &view, bool empty = false)
        : owner(std::move(owner)), empty(empty) {
      for(const auto &variable: view) {
        if(!variable->sort()->is_bool()) { continue; }
        indices.emplace(variable, variables.size());
        parents.push_back(variables.size());
        variables.push_back(variable);
        ranks.push_back(0);
        parity.push_back(false);
      }
    }

    // Find a class representative and the variable's parity relative to it.
    std::pair<std::size_t, bool> find(std::size_t index) const {
      bool difference = false;
      while(parents.at(index) != index) {
        difference = difference != parity.at(index);
        index = parents.at(index);
      }
      return {index, difference};
    }

    // Require a parity relation, joining classes by rank or marking a contradiction.
    void merge(std::size_t left, std::size_t right, bool difference) {
      if(empty) { return; }
      auto [left_root, left_parity] = find(left);
      auto [right_root, right_parity] = find(right);
      bool root_parity = difference != (left_parity != right_parity);
      if(left_root == right_root) {
        if(root_parity) { empty = true; }
        return;
      }
      if(ranks.at(left_root) < ranks.at(right_root)) { std::swap(left_root, right_root); }
      parents.at(right_root) = left_root;
      parity.at(right_root) = root_parity;
      if(ranks.at(left_root) == ranks.at(right_root)) { ++ranks.at(left_root); }
    }

    // Return a known equality or negated equality between two dimensions.
    std::optional<bool> relation(std::size_t left, std::size_t right) const {
      auto [left_root, left_parity] = find(left);
      auto [right_root, right_parity] = find(right);
      if(left_root != right_root) { return std::nullopt; }
      return left_parity != right_parity;
    }

    // Recognize a Boolean variable, constant, or negation of a recognized term.
    std::optional<std::pair<std::size_t, bool>> term(const tf::Expr &expr) const {
      auto &context = expr->context();
      if(expr->sy_equals(context.Bool.False())) { return std::pair<std::size_t, bool>{0, false}; }
      if(expr->sy_equals(context.Bool.True())) { return std::pair<std::size_t, bool>{0, true}; }
      if(auto found = indices.find(expr); found != indices.end()) { return std::pair{found->second, false}; }
      auto application = std::dynamic_pointer_cast<tf::OpAppExpr>(expr);
      if(application && application->$operator() == context.Bool.operators.Not.get()) {
        auto result = term(application->arguments().front());
        if(result) { result->second = !result->second; }
        return result;
      }
      return std::nullopt;
    }
  };

  //*-- BoolEqualityDomain
  BoolEqualityDomain::BoolEqualityDomain(tf::Context &context) : _context(context) {}

  Variables BoolEqualityDomain::select(const Variables &variables) const {
    Variables result;
    for(const auto &variable: variables) {
      if(variable->sort()->is_bool()) { result.insert(variable); }
    }
    return result;
  }

  const BoolEqualityDomain::State &BoolEqualityDomain::_get(const AbstractValue &value) const {
    auto state = dynamic_cast<const State *>(&value);
    if(!state || state->owner != _identity) { throw std::invalid_argument("incompatible Boolean domain value"); }
    return *state;
  }

  void BoolEqualityDomain::_compatible(const State &left, const State &right) const {
    if(left.variables != right.variables) { throw std::invalid_argument("incompatible Boolean dimensions"); }
  }

  AbstractDomain::Value BoolEqualityDomain::bottom(const Variables &variables) const {
    return std::make_unique<State>(_identity, variables, true);
  }

  bool BoolEqualityDomain::is_bottom(const AbstractValue &value) const { return _get(value).empty; }

  AbstractDomain::Value BoolEqualityDomain::abstract_formula(const tf::Expr &formula,
                                                             const Variables &variables) const {
    return _abstract(_context.eval(formula), variables, false);
  }

  AbstractDomain::Value BoolEqualityDomain::_abstract(const tf::Expr &formula, const Variables &variables,
                                                      bool negative) const {
    auto result = std::make_unique<State>(_identity, variables);
    if(auto term = result->term(formula)) {
      result->merge(term->first, 0, !negative != term->second);
      return result;
    }
    auto application = std::dynamic_pointer_cast<tf::OpAppExpr>(formula);
    if(application == nullptr) { return result; }
    const auto &name = application->$operator()->name();
    const auto &arguments = application->arguments();
    if(name == "not") { return _abstract(arguments.front(), variables, !negative); }
    if(name == "and" || name == "or") {
      bool conjunction = (name == "and") != negative;
      Value combined = conjunction ? std::move(result) : bottom(variables);
      for(const auto &argument: arguments) {
        auto part = _abstract(argument, variables, negative);
        combined = conjunction ? meet(*combined, *part) : join(*combined, *part);
      }
      return combined;
    }
    if(name == "=>" && arguments.size() == 2) {
      auto left = _abstract(arguments.front(), variables, !negative);
      auto right = _abstract(arguments.back(), variables, negative);
      return negative ? meet(*left, *right) : join(*left, *right);
    }
    if((name == "=" || name == "distinct" || name == "xor") && arguments.size() == 2) {
      auto left = result->term(arguments.front());
      auto right = result->term(arguments.back());
      if(left && right) {
        bool difference = (left->second != right->second) != ((name != "=") != negative);
        result->merge(left->first, right->first, difference);
      }
    }
    return result;
  }

  AbstractDomain::Value BoolEqualityDomain::meet(const AbstractValue &left, const AbstractValue &right) const {
    const auto &first = _get(left);
    const auto &second = _get(right);
    _compatible(first, second);
    auto result = std::make_unique<State>(first);
    if(second.empty) { result->empty = true; }
    for(std::size_t i = 0; i < second.variables.size() && !result->empty; ++i) {
      auto [root, parity] = second.find(i);
      if(root != i) { result->merge(i, root, parity); }
    }
    return result;
  }

  AbstractDomain::Value BoolEqualityDomain::join(const AbstractValue &left, const AbstractValue &right) const {
    const auto &first = _get(left);
    const auto &second = _get(right);
    _compatible(first, second);
    if(first.empty) { return std::make_unique<State>(second); }
    if(second.empty) { return std::make_unique<State>(first); }
    auto result = std::make_unique<State>(_identity, Variables(first.variables.begin() + 1, first.variables.end()));
    std::map<std::tuple<std::size_t, std::size_t, bool>, std::pair<std::size_t, bool>> representatives;
    for(std::size_t i = 0; i < first.variables.size(); ++i) {
      auto [left_root, left_parity] = first.find(i);
      auto [right_root, right_parity] = second.find(i);
      auto key = std::tuple{left_root, right_root, left_parity != right_parity};
      auto [entry, inserted] = representatives.emplace(key, std::pair{i, left_parity});
      if(!inserted) { result->merge(i, entry->second.first, left_parity != entry->second.second); }
    }
    return result;
  }

  AbstractDomain::Value BoolEqualityDomain::widen(const AbstractValue &previous, const AbstractValue &next) const {
    return join(previous, next);
  }

  bool BoolEqualityDomain::leq(const AbstractValue &left, const AbstractValue &right) const {
    const auto &first = _get(left);
    const auto &second = _get(right);
    _compatible(first, second);
    if(first.empty) { return true; }
    if(second.empty) { return false; }
    for(std::size_t i = 0; i < second.variables.size(); ++i) {
      auto [root, parity] = second.find(i);
      if(root != i && first.relation(i, root) != std::optional<bool>(parity)) { return false; }
    }
    return true;
  }

  AbstractDomain::Value BoolEqualityDomain::_remap(const State &state, const Variables &variables,
                                                   const Renaming &renaming) const {
    auto result = std::make_unique<State>(_identity, variables, state.empty);
    if(state.empty) { return result; }
    auto [constant_root, constant_parity] = state.find(0);
    std::unordered_map<std::size_t, std::pair<std::size_t, bool>> representatives{
            {constant_root, {0, constant_parity}}};
    for(std::size_t i = 1; i < state.variables.size(); ++i) {
      auto variable = state.variables.at(i);
      if(auto found = renaming.find(variable); found != renaming.end()) { variable = found->second; }
      auto target = result->indices.find(variable);
      if(target == result->indices.end()) { continue; }
      auto [root, parity] = state.find(i);
      auto [entry, inserted] = representatives.emplace(root, std::pair{target->second, parity});
      if(!inserted) { result->merge(target->second, entry->second.first, parity != entry->second.second); }
    }
    return result;
  }

  AbstractDomain::Value BoolEqualityDomain::rename(const AbstractValue &value, const Renaming &renaming) const {
    const auto &state = _get(value);
    std::vector<tf::Expr> variables;
    for(std::size_t i = 1; i < state.variables.size(); ++i) {
      auto variable = state.variables.at(i);
      if(auto found = renaming.find(variable); found != renaming.end()) { variable = found->second; }
      if(!variable->is_constant() || !variable->sort()->is_bool()) {
        throw std::invalid_argument("Boolean renaming requires Boolean variables");
      }
      variables.push_back(std::move(variable));
    }
    Variables view(variables.begin(), variables.end());
    if(view.size() != variables.size()) { throw std::invalid_argument("Boolean renaming is not injective"); }
    return _remap(state, view, renaming);
  }

  AbstractDomain::Value BoolEqualityDomain::project(const AbstractValue &value, const Variables &variables) const {
    return _remap(_get(value), variables, {});
  }

  AbstractDomain::Formula BoolEqualityDomain::to_formula(const AbstractValue &value) const {
    const auto &state = _get(value);
    if(state.empty) { return {_context.Bool.False(), true}; }
    std::vector<tf::Expr> formulas;
    for(std::size_t i = 1; i < state.variables.size(); ++i) {
      const auto &variable = state.variables.at(i);
      if(auto constant = state.relation(i, 0)) {
        formulas.push_back(*constant ? variable : _context.Not(variable));
        continue;
      }
      auto [root, parity] = state.find(i);
      if(root != i) {
        formulas.push_back(
                _context.eq(variable, parity ? _context.Not(state.variables.at(root)) : state.variables.at(root)));
      }
    }
    return {formulas.empty() ? _context.Bool.True() : _context.eval(_context.And(std::move(formulas))), true};
  }

} // namespace tapis::analysis::absint
