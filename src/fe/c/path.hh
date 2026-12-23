//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "symbolic_store.hh"

namespace tapis::fe::c {

  //*-- Path
  /// One symbolic store and the antecedent of the next Horn clause.
  class Path {
  public:
    explicit Path(CompilerSession &session);

    //*- properties

    SymbolicStore &store() { return _store; }

    const SymbolicStore &store() const { return _store; }

    //*- methods

    void assume(const Expr &condition);

    void assume(Signature *predicate);

    void assume(Signature *predicate, const std::vector<Expr> &arguments);

    void emit(Signature *predicate) const;

    void emit(Signature *predicate, const std::vector<Expr> &arguments) const;

    void assure(const Expr &condition, Weakness weakness) const;

    /// Start a fresh clause at an invariant, retaining bindings and entry parameters.
    void start_at(Signature *invariant);

  private:
    CompilerSession *_session;
    SymbolicStore _store;
    std::vector<Expr> _predicates;
    std::vector<Expr> _constraints;

    //*- methods

    std::vector<Expr> arguments(const Signature *predicate) const;
  };

} // namespace tapis::fe::c
