//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/learning_view.hh"
#include "tapis/quantifier.hh"

namespace tapis::diagramization {

  //*-- ArrayFamily
  /// The admissible observation tuples of one quantifier block. Use the
  /// same order and domain for discovery and for the lifted definition.
  class ArrayFamily {
  public:
    ArrayFamily(const QuantifierIndices &indices, termface::core::Quantifier kind) : _indices(indices), _kind(kind) {}

    explicit ArrayFamily(std::vector<termface::core::Expr> endpoints);

    //*- properties

    inline const QuantifierIndices &indices() const { return _indices; }

    inline termface::core::Quantifier kind() const { return _kind; }

    inline const std::vector<termface::core::Expr> &endpoints() const { return _endpoints; }

    bool universal() const;

    std::vector<termface::core::Expr> variables() const;

    termface::core::Expr guard(termface::core::Context &context) const;

    //*- methods

    void extend(LearningView &view) const;

  private:
    const QuantifierIndices &_indices;
    termface::core::Quantifier _kind;
    std::vector<termface::core::Expr> _endpoints;
  };

} // namespace tapis::diagramization
