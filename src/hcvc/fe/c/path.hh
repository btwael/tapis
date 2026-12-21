//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "hcvc/module.hh"
#include "symbolic_store.hh"

namespace hcvc::fe::c {

  //*-- Path
  /// One symbolic store and the antecedent of the next Horn clause.
  class Path {
  public:
    explicit Path(Module &module);

    //*- properties

    SymbolicStore &store() {
      return _store;
    }

    const SymbolicStore &store() const {
      return _store;
    }

    //*- methods

    void assume(const Expr &condition);

    void assume(Predicate *predicate);

    void assume(Predicate *predicate, const std::vector<Expr> &arguments);

    void emit(Predicate *predicate) const;

    void emit(Predicate *predicate, const std::vector<Expr> &arguments) const;

    void assure(const Expr &condition, Weakness weakness) const;

    /// Start a fresh clause at an invariant, retaining bindings and entry parameters.
    void start_at(InvariantPredicate *invariant);

  private:
    Module *_module;
    SymbolicStore _store;
    std::vector<Expr> _predicates;
    std::vector<Expr> _constraints;

    //*- methods

    std::vector<Expr> arguments(const Predicate *predicate) const;
  };

}
