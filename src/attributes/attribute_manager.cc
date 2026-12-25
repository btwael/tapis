//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/attributes/attribute_manager.hh"

#include <algorithm>
#include <stdexcept>

namespace tapis::attributes {

  //*-- AttributeManager
  AttributeManager::AttributeManager(const LearningViews &views) { reset(views); }

  void AttributeManager::reset(const LearningViews &views) {
    _attributes.clear();
    _cache.clear();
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
    // Native aggregates are complete scalar dimensions, identified by
    // their column just as a scalar parameter is identified by its symbol.
    if(!lhs || !rhs) {
      if(!left->is_application() || !right->is_application()) {
        throw std::logic_error("Expected an attribute over scalar operators");
      }
      if(!lhs && !rhs) { return left < right; }
      return !lhs;
    }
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

} // namespace tapis::attributes
