//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/diagramization/array_family.hh"

#include <unordered_map>
#include <utility>

namespace tapis::diagramization {

  namespace tf = termface::core;

  namespace {
    const QuantifierIndices no_reads;
  }

  //*-- ArrayFamily
  ArrayFamily::ArrayFamily(std::vector<tf::Expr> endpoints)
      : _indices(no_reads), _kind(tf::Quantifier::exists), _endpoints(std::move(endpoints)) {}

  bool ArrayFamily::universal() const { return _kind == tf::Quantifier::forall; }

  std::vector<tf::Expr> ArrayFamily::variables() const {
    if(!_endpoints.empty()) { return _endpoints; }
    std::vector<tf::Expr> result;
    for(auto index: _indices) { result.push_back(index->quantifier); }
    return result;
  }

  tf::Expr ArrayFamily::guard(tf::Context &context) const {
    std::unordered_map<tf::Expr, tf::Expr> previous;
    std::vector<tf::Expr> conditions;
    auto zero = context.Int.value("0")->expr();
    for(auto index: _indices) {
      const auto &k = index->quantifier;
      auto &last = previous[index->array];
      if(last) { conditions.push_back(context.le(last, k)); }
      last = k;
      if(index->length) {
        conditions.push_back(context.le(zero, k));
        conditions.push_back(context.lt(k, index->length));
      }
    }
    return conditions.empty() ? context.Bool.True() : context.And(std::move(conditions));
  }

  void ArrayFamily::extend(LearningView &view) const {
    for(auto index: _indices) {
      view.dimensions.push_back(index->quantifier);
      view.buckets.emplace_back(index_quantifier_bucket);
      view.dimensions.push_back(index->accessor);
      view.buckets.emplace_back(data_bucket);
    }
  }

} // namespace tapis::diagramization
