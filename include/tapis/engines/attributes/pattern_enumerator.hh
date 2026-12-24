//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <unordered_map>
#include "enumeration_terms.hh"
#include "term_pattern.hh"

namespace tapis::HornICE::qdt {

  //*-- PatternEnumerator
  class PatternEnumerator: public FiniteEnumerator {
  public:
    PatternEnumerator(TermPattern pattern, const Predicate *predicate, const EnumerationTerms &terms,
                      AttributeManager &manager, tf::Context &context);

  private:
    using Substitutions = std::unordered_map<tf::Expr, tf::Expr>;

    TermPattern _pattern;
    EnumerationTerms::Terms _indices, _data;

    //*- methods

    void generate() override;

    void instantiate(std::size_t count, Substitutions &assignment);
  };

} // namespace tapis::HornICE::qdt
