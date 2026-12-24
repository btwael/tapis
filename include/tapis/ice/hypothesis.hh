//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <optional>
#include <unordered_map>
#include "tapis/problem.hh"

namespace tapis::ice {

  //*-- LambdaDefinition
  class LambdaDefinition {
  public:
    LambdaDefinition(const Predicate *predicate, termface::core::Expr body, bool guarded_indices = false);

    //*- properties

    inline const Predicate *predicate() const { return _predicate; }

    inline const termface::core::Expr &body() const { return _body; }

    inline bool guarded_indices() const { return _guarded_indices; }

    //*- methods

    termface::core::Expr bounded_body(unsigned long max_size,
                                      std::optional<termface::core::Quantifier> expand = std::nullopt) const;

  private:
    const Predicate *_predicate;
    termface::core::Expr _body;
    bool _guarded_indices;
  };

  //*-- Hypothesis
  using Hypothesis = std::unordered_map<const Predicate *, LambdaDefinition>;

} // namespace tapis::ice
