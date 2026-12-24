//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include "tapis/bucket.hh"
#include "termface/core/context.hh"

namespace tapis {

  //*-- ParameterInfo
  /// Source information that cannot be recovered from a logical sort.
  struct ParameterInfo {
    std::string name;
    bool is_unsigned = false;
    bool is_shadow = false;
    bool is_data = false;
  };

  //*-- PredicateKind
  enum class PredicateKind { ordinary, invariant, precondition, summary };

  //*-- View
  /// Learning dimensions may change without changing the predicate signature.
  using View = BucketedView<termface::core::Expr>;

  //*-- Predicate
  class Predicate {
  public:
    explicit Predicate(termface::core::Expr symbol, std::vector<ParameterInfo> info = {},
                       PredicateKind kind = PredicateKind::ordinary);

    //*- properties

    inline const termface::core::Expr &symbol() const { return _symbol; }

    const std::string &name() const;

    inline PredicateKind kind() const { return _kind; }

    inline const std::vector<termface::core::Expr> &parameters() const { return _parameters; }

    inline const ParameterInfo &parameter_info(std::size_t position) const { return _info.at(position); }

    /// Canonical size term for a SizedArray, empty for other sorts.
    inline const termface::core::Expr &length(std::size_t position) const { return _lengths.at(position); }

    inline const std::vector<BucketId> &parameter_buckets() const { return _parameter_buckets; }

    inline const View &view() const { return _view; }

    //*- methods

    /// Keep the canonical parameters, lengths and annotations under a fresh symbol.
    Predicate fresh_copy(const std::string &prefix) const;

    termface::core::Expr apply(std::vector<termface::core::Expr> arguments) const;

    /// Apply a definition over the canonical parameters to the arguments of an occurrence.
    termface::core::Expr instantiate(const termface::core::Expr &body, const termface::core::Expr &atom) const;

    /// Only this declaration's canonical parameters may occur free in a definition.
    bool accepts_definition(const termface::core::Expr &body) const;

    void set_parameter_buckets(std::vector<BucketId> buckets);

    void set_view(View view);

  private:
    termface::core::Expr _symbol;
    PredicateKind _kind;
    std::vector<termface::core::Expr> _parameters;
    std::vector<ParameterInfo> _info;
    std::vector<termface::core::Expr> _lengths;
    std::vector<BucketId> _parameter_buckets;
    View _view;
  };

  /// A nullary predicate is represented by its Boolean symbol.
  const std::vector<termface::core::Expr> &arguments_of(const termface::core::Expr &atom);

  //*-- CHCClause
  /// Universally close (guard and body) => head. A query has a false head.
  struct CHCClause {
    std::vector<termface::core::Expr> variables;
    termface::core::Expr guard;
    std::vector<termface::core::Expr> body;
    termface::core::Expr head;

    //*- properties

    bool is_query() const;

    inline bool is_fact() const { return body.empty() && !is_query(); }

    inline bool is_linear() const { return body.size() <= 1; }

    //*- methods

    termface::core::Expr formula() const;
  };

  //*-- Assertion
  /// Construct the formula from the clause so that the two cannot diverge.
  class Assertion {
  public:
    explicit Assertion(termface::core::Expr formula);

    explicit Assertion(CHCClause clause);

    //*- properties

    inline const termface::core::Expr &formula() const { return _formula; }

    inline const std::optional<CHCClause> &chc() const { return _chc; }

  private:
    termface::core::Expr _formula;
    std::optional<CHCClause> _chc;
  };

  //*-- Theory
  enum class Theory { boolean, integer, array };

  //*-- ProblemInfo
  struct ProblemInfo {
    std::set<Theory> theories;
    std::size_t facts = 0;
    std::size_t rules = 0;
    std::size_t queries = 0;
    bool is_chc = true;
    bool is_linear = true;
  };

  //*-- Solution
  /// Each predicate symbol maps to a Boolean formula over its canonical parameters.
  using Solution = std::unordered_map<termface::core::Expr, termface::core::Expr>;

  //*-- Preanalysis
  struct Preanalysis {
    Solution invariants;
    bool converged = false;
    bool certified = false;
    bool strengthened = false;
  };

  //*-- Problem
  /// The caller's Termface context must outlive the problem and its solutions.
  class Problem {
  public:
    /// Record actual argument signedness when it differs from the declaration.
    using ArgumentSignedness = std::unordered_map<termface::core::Expr, std::vector<bool>>;

    Problem(termface::core::Context &context, std::vector<Predicate> predicates, std::vector<Assertion> assertions,
            ArgumentSignedness signedness = {});

    //*- properties

    inline termface::core::Context &context() const { return *_context; }

    inline const std::vector<Predicate> &predicates() const { return _predicates; }

    inline const std::vector<Assertion> &assertions() const { return _assertions; }

    /// Absent until the structural analysis has run on this problem.
    inline const std::optional<ProblemInfo> &info() const { return _info; }

    inline const std::optional<Preanalysis> &preanalysis() const { return _preanalysis; }

    inline const ArgumentSignedness &argument_signedness() const { return _signedness; }

    /// Look up a declaration by symbol identity, independently of local variable names.
    const Predicate *find_predicate(const termface::core::Expr &symbol) const;

    //*- methods

    const Predicate &predicate_of(const termface::core::Expr &atom) const;

    bool is_unsigned_argument(const termface::core::Expr &atom, std::size_t position) const;

    void set_preanalysis(Preanalysis result);

    void set_parameter_buckets(const termface::core::Expr &symbol, std::vector<BucketId> buckets);

    inline void set_info(ProblemInfo info) { _info = std::move(info); }

  private:
    termface::core::Context *_context;
    std::vector<Predicate> _predicates;
    std::vector<Assertion> _assertions;
    std::optional<ProblemInfo> _info;
    ArgumentSignedness _signedness;
    std::optional<Preanalysis> _preanalysis;
    std::unordered_map<termface::core::Expr, std::size_t> _positions;
  };

  /// Instantiate a solution formula on the actual arguments of a predicate occurrence.
  termface::core::Expr instantiate(const Problem &problem, const Solution &solution, const termface::core::Expr &atom);

} // namespace tapis
