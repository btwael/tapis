//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/attributes/enumeration_terms.hh"

#include <utility>
#include "tapis/engines/attributes/domains/boolean.hh"

namespace tapis::HornICE::qdt {

  //*-- EnumerationTerms
  EnumerationTerms::EnumerationTerms(const LearningView &view, tf::Context &, Terms indices)
      : _indices(std::move(indices)) {
    if(!_indices.empty()) { _buckets[index_bucket] = _indices; }
    for(std::size_t i = 0; i < view.dimensions.size(); ++i) {
      const auto &term = view.dimensions[i];
      const auto &bucket = view.buckets.at(i);
      if(term->sort()->is_bool()) {
        _booleans.push_back(term);
      } else if(term->sort()->is_int()) {
        if(bucket == index_quantifier_bucket) {
          _quantifiers.push_back(term);
          _buckets[index_bucket].push_back(term);
        } else {
          _buckets[bucket].push_back(term);
        }
        (bucket == data_bucket ? _data : _indices).push_back(term);
      }
    }
    if(get_options().ice.learner.mix_data_indexes) {
      _indices.insert(_indices.end(), _data.begin(), _data.end());
      _buckets.clear();
      _buckets[index_bucket] = _indices;
    }
  }

  void EnumerationTerms::create_enumerators(const Predicate *predicate, AttributeManager &manager, tf::Context &context,
                                            Enumerators &index_enumerators, Enumerators &data_enumerators) const {
    const auto &options = get_options().ice.learner;
    if(!_booleans.empty()) {
      data_enumerators.push_back(std::make_unique<BooleanEnumerator>(predicate, _booleans, manager, context));
    }
    for(const auto &[bucket, terms]: _buckets) {
      bool data = bucket == data_bucket;
      auto &enumerators = data ? data_enumerators : index_enumerators;
      for(auto domain: data ? options.data_domains : options.index_domains) {
        if(!data && domain == AttributeDomain::Kmod0) { continue; }
        enumerators.push_back(create_enumerator(domain, predicate, terms, manager, context));
      }
    }
    if(!_quantifiers.empty() && options.index_domains.count(AttributeDomain::Kmod0)) {
      index_enumerators.push_back(create_enumerator(AttributeDomain::Kmod0, predicate, _quantifiers, manager, context));
    }
  }

} // namespace tapis::HornICE::qdt
