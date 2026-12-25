//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include <z3++.h>
#include "tapis/problem.hh"

namespace tapis::ice {

  //*-- DatapointValues
  using DatapointValues = std::unordered_map<termface::core::Expr, termface::core::Value>;

  /// Read a dimension, deriving size(a) from a concrete array before projection.
  termface::core::Value dimension_value(const DatapointValues &values, const termface::core::Expr &dimension);

  //*-- Datapoint
  /// A concrete sample or a projection. The Boolean represents membership in
  /// the learned invariant, independently of the values used to test attributes.
  class Datapoint {
  public:
    //*- properties

    inline const Predicate *predicate() const { return _predicate; }

    inline const DatapointValues &values() const { return _values; }

    inline const std::string &hash() const { return _hash; }

    inline const z3::expr &constant() const { return _constant; }

  private:
    Datapoint(const Predicate *predicate, DatapointValues values, std::string hash, z3::expr constant)
        : _predicate(predicate), _values(std::move(values)), _hash(std::move(hash)), _constant(std::move(constant)) {}

    const Predicate *_predicate;
    DatapointValues _values;
    std::string _hash;
    z3::expr _constant;

    //*- friends

    friend class DatapointManager;
  };

  //*-- Datapoints
  using Datapoints = std::vector<const Datapoint *>;

  //*-- DatapointConstraint
  class DatapointConstraint {
  public:
    //*- properties

    inline const Datapoints &datapoints() const { return _datapoints; }

    inline const z3::expr &formula() const { return _formula; }

  private:
    DatapointConstraint(Datapoints points, z3::expr formula)
        : _datapoints(std::move(points)), _formula(std::move(formula)) {}

    Datapoints _datapoints;
    z3::expr _formula;

    //*- friends

    friend class DatapointManager;
  };

  //*-- DatapointConstraints
  using DatapointConstraints = std::vector<const DatapointConstraint *>;

  //*-- DatapointManager
  /// Owns the samples referenced by sets and attribute caches. Concrete and
  /// projected samples use separate managers in the same Z3 context.
  class DatapointManager {
  public:
    explicit DatapointManager(z3::context &context);

    ~DatapointManager();

    DatapointManager(const DatapointManager &) = delete;

    DatapointManager &operator=(const DatapointManager &) = delete;

    //*- properties

    std::size_t size() const;

    //*- methods

    const Datapoint *get_concrete_datapoint(const Predicate *predicate,
                                            const std::vector<termface::core::Value> &arguments);

    const Datapoint *get_datapoint(const Predicate *predicate, const DatapointValues &values);

    const DatapointConstraint *get_constraint(Datapoints points, z3::expr formula);

    const DatapointConstraint *get_implication(Datapoints antecedents, const Datapoint *consequent);

    void clear();

  private:
    class ArrayTable;

    z3::context &_context;

    std::unordered_map<termface::core::Expr, std::size_t> _dimensions;
    std::unique_ptr<ArrayTable> _arrays;
    std::unordered_map<const Predicate *, std::unordered_map<std::string, Datapoint>> _points;
    std::unordered_map<unsigned, DatapointConstraint> _constraints;
  };

  //*-- Classification
  enum class Classification { negative, unknown, positive };

  //*-- ForceResult
  struct ForceResult {
    Datapoints positive;
    Datapoints negative;
  };

  //*-- SolverUnknown
  class SolverUnknown: public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
  };

  //*-- DatapointSet
  class DatapointSet {
  public:
    explicit DatapointSet(z3::context &context) : _solver(context) {}

    DatapointSet(const DatapointSet &) = delete;

    DatapointSet &operator=(const DatapointSet &) = delete;

    ~DatapointSet();

    //*- properties

    inline const Datapoints &datapoints() const { return _datapoints; }

    inline const DatapointConstraints &constraints() const { return _constraints; }

    inline bool is_consistent() const { return _consistent; }

    Classification classification(const Datapoint *point) const;

    //*- methods

    inline bool add_constraint(const DatapointConstraint *constraint) { return add_constraints({constraint}); }

    bool add_constraints(const DatapointConstraints &constraints);

    bool add_equalities(const std::vector<std::pair<const Datapoint *, const Datapoint *>> &pairs);

    void clear();

    /// Borrow the solver in a nested scope. The parent must outlive the trial.
    DatapointSet working_copy() &;

    bool sat(const Datapoints &points, Classification label);

    /// Return all newly forced labels, or nullopt without committing a conflict.
    std::optional<ForceResult> force(const Datapoints &points, Classification label);

  private:
    explicit DatapointSet(DatapointSet *parent);

    z3::solver _solver;
    DatapointSet *_parent = nullptr;
    bool _has_trial = false;
    bool _consistent = true;

    DatapointConstraints _constraints;
    std::unordered_set<const DatapointConstraint *> _registered;

    Datapoints _datapoints;
    std::unordered_map<const Datapoint *, Classification> _classifications;
    std::unordered_map<unsigned, const Datapoint *> _unknown;

    //*- methods

    void check_active() const;

    bool decided(z3::check_result result) const;

    bool refresh(ForceResult *changes = nullptr);

    z3::expr_vector assumptions(const Datapoints &points, Classification label) const;
  };

} // namespace tapis::ice
