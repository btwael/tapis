//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/diagramization/composition.hh"

namespace tapis::diagramization {

  //*-- Composition
  const Composition::Branches &Composition::split(const Predicate *predicate) {
    if(auto it = _branches.find(predicate); it != _branches.end()) { return it->second; }

    auto left = predicate->fresh_copy(predicate->name() + "!left");
    auto right = predicate->fresh_copy(predicate->name() + "!right");
    return _branches.try_emplace(predicate, std::move(left), std::move(right)).first->second;
  }

  void Composition::transform(Problem &problem) {
    for(const auto &[predicate, branches]: _branches) { problem.replace(predicate, &branches.first, &branches.second); }
  }

  z3::expr Composition::project(const ice::Datapoint *, const Predicate *predicate, const ice::DatapointValues &values,
                                const Next &next) const {
    auto it = _branches.find(predicate);
    if(it == _branches.end()) { return next(predicate, values); }

    auto left = next(&it->second.first, values);
    auto right = next(&it->second.second, values);
    return _connective == Connective::conjunction ? left && right : left || right;
  }

  void Composition::lift(ice::Hypothesis &hypothesis) const {
    for(const auto &[predicate, branches]: _branches) {
      auto &context = predicate->symbol()->context();
      const auto &left = hypothesis.at(&branches.first);
      const auto &right = hypothesis.at(&branches.second);
      auto body = _connective == Connective::conjunction ? context.And(left.body(), right.body())
                                                         : context.Or(left.body(), right.body());
      auto guarded = left.guarded_indices() && right.guarded_indices();
      hypothesis.erase(&branches.first);
      hypothesis.erase(&branches.second);
      hypothesis.emplace(predicate, ice::LambdaDefinition(predicate, std::move(body), guarded));
    }
  }

} // namespace tapis::diagramization
