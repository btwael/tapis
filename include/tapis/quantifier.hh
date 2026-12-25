//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <map>
#include <memory>
#include <vector>
#include "tapis/problem.hh"
#include "tapis/quantification_plan.hh"

namespace tapis {

  //*-- QuantifierInfo
  class QuantifierInfo {
  public:
    termface::core::Expr quantifier;
    termface::core::Expr accessor;
    const Predicate *predicate;
    termface::core::Expr array;
    termface::core::Expr length;

    //*- methods

    termface::core::Expr read() const;
  };

  using QuantifierIndices = std::vector<QuantifierInfo *>;

  //*-- QuantifierBlock
  /// A single scope. Index ordering and empty-domain guards are local to this block.
  class QuantifierBlock {
  public:
    explicit QuantifierBlock(const QuantifierSpec &spec) : _spec(spec) {}

    //*- properties

    inline termface::core::Quantifier kind() const { return _spec.kind; }

    inline const QuantifierIndices &indices(const Predicate *predicate) const { return _indices.at(predicate); }

    inline bool selects(const std::string &name) const { return _spec.arrays.empty() || _spec.arrays.contains(name); }

  private:
    QuantifierSpec _spec;
    std::map<const Predicate *, QuantifierIndices> _indices;

    friend class QuantifierManager;
  };

  //*-- QuantifierManager
  class QuantifierManager {
  public:
    QuantifierManager(const Problem &problem, unsigned long quantifier_per_array);

    QuantifierManager(const Problem &problem, unsigned long quantifier_per_array, const QuantificationPlan &plan);

    //*- properties

    inline const Problem &problem() const { return _problem; }

    inline termface::core::Context &context() const { return _problem.context(); }

    inline QuantificationPlan::Connective connective() const { return _connective; }

    std::size_t depth() const;

    inline bool has_native_arrays() const { return _native_arrays; }

    inline unsigned long width() const { return _width; }

    const QuantifierBlock *block(std::size_t depth, bool right = false) const;

    /// All available observations for program attribute synthesis.
    inline const QuantifierIndices &quantifiers(const Predicate *predicate) const { return _quantifiers.at(predicate); }

    inline const QuantifierIndices &injected_accesses(const Predicate *predicate) const {
      return _injected_access_variables.at(predicate);
    }

    /// Includes arrays whose first index will be introduced by refinement.
    bool can_quantify(const Predicate *predicate) const;

    //*- methods

    void increase(unsigned long count);

    /// Bind one scope, leaving outer observations available to the preceding passes.
    termface::core::Expr quantify_block(const Predicate *predicate, termface::core::Expr body,
                                        const QuantifierIndices &indices, termface::core::Quantifier kind,
                                        bool only_substitute = false) const;

    /// Bind a standalone classifier using the configured prefix.
    termface::core::Expr quantify(const Predicate *predicate, termface::core::Expr body) const;

    termface::core::Expr quantify(const Predicate *predicate, termface::core::Expr body,
                                  termface::core::Quantifier kind, bool only_substitute = false) const;

  private:
    const Problem &_problem;
    QuantificationPlan::Connective _connective;
    std::vector<QuantifierBlock> _left, _right;
    std::map<const Predicate *, QuantifierIndices> _quantifiers;
    std::map<const Predicate *, QuantifierIndices> _injected_access_variables;
    std::vector<std::unique_ptr<QuantifierInfo>> _storage;
    bool _native_arrays = false;
    unsigned long _width = 0;
    unsigned long _qc = 0;

    //*- methods

    void add_indices(unsigned long count, bool inject);
  };

} // namespace tapis
