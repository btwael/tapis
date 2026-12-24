//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/attributes/pattern_enumerator.hh"

#include <utility>

namespace tapis::HornICE::qdt {

  //*-- PatternEnumerator
  PatternEnumerator::PatternEnumerator(TermPattern pattern, const Predicate *predicate, const EnumerationTerms &terms,
                                       AttributeManager &manager, tf::Context &context)
      : FiniteEnumerator(predicate, {}, manager, context), _pattern(std::move(pattern)), _indices(terms.indices()),
        _data(terms.data()) {}

  void PatternEnumerator::generate() {
    Substitutions assignment;
    instantiate(_pattern.indices.size() + _pattern.data.size(), assignment);
  }

  // Traverse the product in the original order, without materializing every assignment.
  void PatternEnumerator::instantiate(std::size_t count, Substitutions &assignment) {
    if(count == 0) {
      auto formula = context().substitute_free_constants(_pattern.formula, assignment);
      emit(formula);
      return;
    }
    auto i = count - 1;
    bool data = i >= _pattern.indices.size();
    const auto &variable = data ? _pattern.data[i - _pattern.indices.size()] : _pattern.indices[i];
    for(const auto &term: data ? _data : _indices) {
      assignment[variable] = term;
      instantiate(i, assignment);
    }
  }

} // namespace tapis::HornICE::qdt
