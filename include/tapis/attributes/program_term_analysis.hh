//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <map>
#include <utility>
#include <vector>
#include "tapis/learning_view.hh"
#include "term_pattern.hh"

namespace tapis {
  class QuantifierManager;
} // namespace tapis

namespace tapis::attributes {

  //*-- ProgramTermAnalysis
  /// Collect terms once from a fixed problem. Projection depends on the
  /// current quantifiers and on which scalar dimensions survived reduction.
  class ProgramTermAnalysis {
  public:
    struct Projection {
      std::vector<tf::Expr> indices;
      std::vector<tf::Expr> properties;
    };

    explicit ProgramTermAnalysis(const Problem &problem);

    //*- properties

    inline unsigned long initial_value_bound() const { return _initial_value_bound; }

    inline const std::vector<TermPattern> &patterns() const { return _patterns; }

    inline const std::vector<tf::Expr> &stored_integers() const { return _stored_integers; }

    //*- methods

    Projection project(const Predicate *predicate, const LearningView &view, const QuantifierManager &manager) const;

  private:
    class Collector;

    struct PropertyAccess {
      std::vector<tf::Expr> variables;
      tf::Expr array1, index1;
      tf::Expr array2, index2;
    };

    unsigned long _initial_value_bound = 0;
    std::vector<TermPattern> _patterns;
    std::vector<tf::Expr> _stored_integers;
    std::vector<std::pair<const Predicate *, tf::Expr>> _indices;
    std::map<const Predicate *, std::vector<PropertyAccess>> _properties;
    std::map<const Predicate *, std::vector<std::pair<tf::Expr, tf::Expr>>> _index_guards;
  };

} // namespace tapis::attributes
