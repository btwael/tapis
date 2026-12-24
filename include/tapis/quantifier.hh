//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <map>
#include <memory>
#include "tapis/problem.hh"

namespace tapis {

  //*-- QuantifierInfo
  class QuantifierInfo {
  public:
    termface::core::Expr quantifier;
    termface::core::Expr accessor;
    const Predicate *predicate;
    termface::core::Expr array;
    termface::core::Expr length;
  };

  //*-- QuantifierManager
  class QuantifierManager {
  public:
    QuantifierManager(const Problem &problem, unsigned long quantifier_per_array);

    //*- properties

    inline const Problem &problem() const { return _problem; }

    inline termface::core::Context &context() const { return _problem.context(); }

    inline const std::vector<QuantifierInfo *> &quantifiers(const Predicate *predicate) const {
      return _quantifiers.at(predicate);
    }

    inline const std::vector<QuantifierInfo *> &injected_accesses(const Predicate *predicate) const {
      return _injected_access_variables.at(predicate);
    }

    /// Includes arrays whose first index will be introduced by refinement.
    bool can_quantify(const Predicate *predicate) const;

    //*- methods

    void increase(unsigned long count);

    /// Bind the array indices used in the learned formula.
    termface::core::Expr quantify(const Predicate *predicate, termface::core::Expr body,
                                  termface::core::Quantifier kind = termface::core::Quantifier::forall,
                                  bool only_substitute = false) const;

  private:
    const Problem &_problem;
    std::map<const Predicate *, std::vector<QuantifierInfo *>> _quantifiers;
    std::map<const Predicate *, std::vector<QuantifierInfo *>> _injected_access_variables;
    std::vector<std::unique_ptr<QuantifierInfo>> _storage;
    unsigned long _qc = 0;

    //*- methods

    void add_indices(unsigned long count, bool inject);
  };

} // namespace tapis
