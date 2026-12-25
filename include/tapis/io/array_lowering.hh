//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "termface/core/context.hh"

namespace tapis {

  //*-- ArrayLowering
  /// Expand SizedArray terms into array and length pairs for SMT-LIB export.
  /// Share one instance across the declarations and assertions of a problem.
  class ArrayLowering {
  public:
    /// Only lower aggregates when the caller can emit their recursive definitions.
    struct Prefixes {
      termface::core::Expr sum;
      termface::core::Expr count;
      termface::core::Expr interval_sum;
      termface::core::Expr interval_count;
    };

    explicit ArrayLowering(termface::core::Context &context, Prefixes *prefixes = nullptr);

    //*- methods

    /// Reserve free names across assertions before generating length symbols.
    void reserve(const termface::core::Expr &expression);

    /// Lower a formula, scalar term or predicate symbol.
    termface::core::Expr lower(const termface::core::Expr &expression);

    /// Each sized array becomes two consecutive terms, data followed by length.
    std::vector<termface::core::Expr> expand(const std::vector<termface::core::Expr> &terms);

  private:
    struct Term {
      termface::core::Expr value;
      termface::core::Expr length;
    };

    termface::core::Context &_context;
    termface::core::Expr _zero;
    Prefixes *_prefixes;
    std::unordered_map<termface::core::Expr, Term> _cache;
    std::unordered_set<std::string> _names;

    //*- methods

    Term translate(const termface::core::Expr &expression);

    Term translate_constant(const termface::core::Expr &expression);

    Term translate_operation(const termface::core::OpAppExpr &operation);

    termface::core::Expr aggregate(const std::vector<Term> &arguments, bool count);

    termface::core::Expr translate_quantifier(const termface::core::QuantifiedExpr &quantified);

    termface::core::Expr in_bounds(const termface::core::Expr &index, const termface::core::Expr &length) const;

    termface::core::Expr read(const termface::core::Expr &array, const termface::core::Expr &index);

    termface::core::Expr equal(const Term &left, const Term &right) const;
  };

} // namespace tapis
