//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/attributes/attribute.hh"

#include <algorithm>
#include <stdexcept>

namespace tapis::HornICE::qdt {

  namespace {

    tf::Expr sized_array_of(const tf::Expr &term) {
      auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(term);
      if(app && app->$operator() == term->context().SizedArray.operators.size.get()) {
        return app->arguments().front();
      }
      return nullptr;
    }

  } // namespace

  //*-- evaluate_term()
  // Read only the dimensions occurring in this attribute. A diagram can have many more.
  tf::Value evaluate_term(const tf::Expr &term, const Datapoint *diagram) {
    if(term->is_constant()) { return diagram->values().at(term); }
    if(term->is_literal()) { return std::static_pointer_cast<tf::Literal>(term)->value(); }
    if(auto operation = std::dynamic_pointer_cast<tf::OpAppExpr>(term)) {
      if(operation->$operator() == term->context().SizedArray.operators.size.get()) {
        // Array elimination leaves a scalar length in the diagram.
        const auto &scalars = diagram->values();
        if(auto it = scalars.find(term); it != scalars.end()) { return it->second; }
        for(const auto &[dimension, value]: scalars) {
          if(sized_array_of(dimension) == operation->arguments().front()) { return value; }
        }
        throw std::logic_error("Missing array length in diagram");
      }
      std::vector<tf::Value> arguments;
      arguments.reserve(operation->arguments().size());
      for(const auto &argument: operation->arguments()) { arguments.push_back(evaluate_term(argument, diagram)); }
      if(auto value = operation->$operator()->evaluate(arguments)) { return *value; }
    }
    throw std::logic_error("Could not evaluate attribute term " + term->context().to_string(term));
  }

  //*-- project_term()
  std::optional<tf::Expr> project_term(const LearningView &view, const tf::Expr &term) {
    if(term->is_literal()) { return term; }
    if(term->is_constant()) {
      auto alias = view.aliases.find(term);
      const auto &variable = alias == view.aliases.end() ? term : alias->second;
      if(std::find(view.dimensions.begin(), view.dimensions.end(), variable) == view.dimensions.end()) {
        return std::nullopt;
      }
      return variable;
    }
    if(auto array = sized_array_of(term)) {
      // Substitution can rebuild size(a). Match the array by symbol identity.
      for(const auto &[alias, representative]: view.aliases) {
        if(sized_array_of(alias) == array) { return representative; }
      }
      for(const auto &dimension: view.dimensions) {
        if(sized_array_of(dimension) == array) { return dimension; }
      }
      return std::nullopt;
    }

    // A residual quantifier or uninterpreted function cannot be evaluated on a diagram.
    auto application = std::dynamic_pointer_cast<tf::OpAppExpr>(term);
    if(!application) { return std::nullopt; }
    std::vector<tf::Expr> arguments;
    bool changed = false;
    for(const auto &argument: application->arguments()) {
      auto projected = project_term(view, argument);
      if(!projected) { return std::nullopt; }
      changed |= *projected != argument;
      arguments.push_back(*projected);
    }
    return changed ? term->context().apply(*application->$operator(), std::move(arguments)) : term;
  }

  //*-- Attribute
  Attribute::Attribute(const Predicate *predicate, tf::Expr constraint)
      : _predicate(predicate), _constraint(std::move(constraint)) {}

  bool Attribute::satisfied_by(const Datapoint *diagram) const {
    if(auto cached = _sat_cache.find(diagram); cached != _sat_cache.end()) { return cached->second; }
    auto result = std::dynamic_pointer_cast<tf::BoolValue>(evaluate_term(_constraint, diagram));
    if(!result) { throw std::logic_error("Expected a Boolean attribute"); }
    _sat_cache.emplace(diagram, result->value());
    return result->value();
  }

  bool Attribute::separates(const Datapoints &group) const {
    if(group.size() < 2) { return false; }
    bool first = satisfied_by(group.front());
    return std::any_of(group.begin() + 1, group.end(), [&](auto point) { return satisfied_by(point) != first; });
  }

  //*-- AttributeManager
  AttributeManager::AttributeManager(const LearningViews &views) {
    for(const auto &[predicate, view]: views) { _attributes.try_emplace(predicate); }
  }

  // Compare operator trees structurally, while keeping distinct constants with the same spelling separate.
  bool AttributeManager::ConstraintLess::operator()(const tf::Expr &left, const tf::Expr &right) const {
    if(left == right) { return false; }
    if(left->is_constant() || right->is_constant()) {
      return left->is_constant() != right->is_constant() ? left->is_constant() : left < right;
    }
    if(left->is_literal() || right->is_literal()) {
      if(left->is_literal() != right->is_literal()) { return left->is_literal(); }
      return std::static_pointer_cast<tf::Literal>(left)->value()->to_string() <
             std::static_pointer_cast<tf::Literal>(right)->value()->to_string();
    }
    auto lhs = std::dynamic_pointer_cast<tf::OpAppExpr>(left);
    auto rhs = std::dynamic_pointer_cast<tf::OpAppExpr>(right);
    if(!lhs || !rhs) { throw std::logic_error("Expected an attribute over scalar operators"); }
    if(lhs->$operator() != rhs->$operator()) {
      return std::less<const tf::Operator *>()(lhs->$operator(), rhs->$operator());
    }
    return std::lexicographical_compare(lhs->arguments().begin(), lhs->arguments().end(), rhs->arguments().begin(),
                                        rhs->arguments().end(), *this);
  }

  const Attribute *AttributeManager::get_attribute(const Predicate *predicate, const tf::Expr &constraint) {
    auto [it, inserted] = _cache[predicate].try_emplace(constraint, predicate, constraint);
    if(inserted) { _attributes[predicate].push_back(&it->second); }
    return &it->second;
  }

} // namespace tapis::HornICE::qdt
