//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace tapis {

  //*-- BucketId
  using BucketId = std::string;

  inline constexpr const char *index_bucket = "index";
  inline constexpr const char *index_quantifier_bucket = "index.quantifier";
  inline constexpr const char *data_bucket = "data";
  inline constexpr const char *ordinary_bucket = "ordinary";

  /// Conflicting roles get a private bucket within the predicate.
  inline BucketId mixed_bucket(std::size_t position) { return "mixed:" + std::to_string(position); }

  inline bool is_mixed_bucket(const BucketId &bucket) { return bucket.compare(0, 6, "mixed:") == 0; }

  /// Ordinary scalars and mixed roles can still bound a quantified index.
  inline bool is_index_candidate(const BucketId &bucket) {
    return bucket == index_bucket || bucket == index_quantifier_bucket || bucket == ordinary_bucket ||
           is_mixed_bucket(bucket);
  }

  //*-- BucketedView
  template<typename Dimension>
  struct BucketedView {
    std::vector<Dimension> dimensions;
    std::vector<BucketId> buckets;
  };

} // namespace tapis
