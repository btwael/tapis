//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/attributes/domains/bound.hh"

#include <string>

namespace tapis::HornICE::qdt {

  //*-- separating_bound()
  tf::Expr separating_bound(const Enumerator::Terms &bases, const Datapoints &group) {
    if(group.size() < 2) { return nullptr; }
    for(const auto &base: bases) {
      auto first = evaluate_term(base, group.front());
      for(std::size_t i = 1; i < group.size(); ++i) {
        auto next = evaluate_term(base, group[i]);
        if(first->equals(next)) { continue; }
        // The smaller observed value is a separating non-strict bound.
        auto &context = base->context();
        auto test = context.le(base, first->expr());
        if(!std::static_pointer_cast<tf::BoolValue>(evaluate_term(test, group[i]))->value()) { return test; }
        return context.le(base, next->expr());
      }
    }
    return nullptr;
  }

  //*-- BoundEnumerator
  tf::Expr BoundEnumerator::separator(const Datapoints &group) const { return separating_bound(_bases, group); }

  void BoundEnumerator::enumerate() {
    if(_bound == 0) { _bases = build_bases(); }
    auto upper = context().Int.value(std::to_string(_bound))->expr();
    auto lower = context().Int.value(std::to_string(-_bound))->expr();
    for(const auto &base: _bases) {
      if(_bound != 0) { emit(context().le(base, lower)); }
      emit(context().le(base, upper));
    }
    ++_bound;
  }

} // namespace tapis::HornICE::qdt
