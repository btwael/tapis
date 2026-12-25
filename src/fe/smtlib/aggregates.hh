//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <unordered_map>
#include "termface/smtlib/interpreter.hh"
#include "../../io/aggregate_definition.hh"

namespace tapis::fe::smtlib {

  //*-- Aggregates
  /// Type-check aggregate calls as ordinary SMT-LIB functions, then replace
  /// them by Tapis terms using declaration identity after let/define expansion.
  class Aggregates {
  public:
    //*- properties

    inline bool declaring() const { return _declaring; }

    //*- methods

    void interpret(termface::smtlib::Interpreter &interpreter, const termface::smtlib::Command &command);

    termface::core::Expr translate(const termface::core::Expr &expression);

  private:
    bool _declaring = false;
    std::unordered_map<termface::core::Expr, io::AggregateDefinition> _functions;
    std::unordered_map<termface::core::Expr, termface::core::Expr> _translated;

    //*- methods

    void declare(termface::smtlib::Interpreter &interpreter, const termface::smtlib::DeclareFun &declaration,
                 io::AggregateDefinition definition);

    void prepare(termface::smtlib::Interpreter &interpreter, const termface::smtlib::Term &term);

    termface::core::Expr rewrite(const termface::core::Expr &expression);
  };

} // namespace tapis::fe::smtlib
