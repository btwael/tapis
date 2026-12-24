//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <map>
#include "enumerator.hh"

namespace tapis::HornICE::qdt {

  //*-- EnumerationTerms
  /// Numeric domains enumerate within each bucket. Program patterns can
  /// explicitly relate terms from different buckets, e.g. a[k] == k.
  class EnumerationTerms {
  public:
    using Terms = Enumerator::Terms;
    using Enumerators = std::vector<std::unique_ptr<Enumerator>>;

    EnumerationTerms(const LearningView &view, tf::Context &context, Terms indices = {});

    //*- properties

    inline const Terms &indices() const { return _indices; }

    inline const Terms &data() const { return _data; }

    //*- methods

    void create_enumerators(const Predicate *predicate, AttributeManager &manager, tf::Context &context,
                            Enumerators &index_enumerators, Enumerators &data_enumerators) const;

  private:
    Terms _indices, _data, _booleans, _quantifiers;
    std::map<BucketId, Terms> _buckets;
  };

} // namespace tapis::HornICE::qdt
