//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <memory>
#include <optional>
#include <utility>
#include "termface/core/expr.hh"

namespace tapis::aggregation {

  //*-- Term
  /// An integer aggregate over [lower, upper). Only SizedArray clips this interval.
  class Term {
  public:
    enum class Kind { sum, count };

    static termface::core::Expr make(termface::core::Expr array, termface::core::Expr lower, termface::core::Expr upper,
                                     termface::core::Expr target = nullptr);

    static std::optional<Term> match(const termface::core::Expr &expression);

    //*- properties

    inline Kind kind() const { return _kind; }

    inline bool native() const { return _application->is_uf_app(); }

    inline termface::core::Expr expression() const { return _application; }

    inline const termface::core::Expr &array() const { return _application->arguments()[0]; }

    inline const termface::core::Expr &lower() const { return _application->arguments()[1]; }

    inline const termface::core::Expr &upper() const { return _application->arguments()[2]; }

    /// Only count has a fourth argument. It can itself depend on quantified indices.
    termface::core::Expr counted_value() const;

    //*- methods

    /// Aggregate the same array and counted value over [0, end).
    termface::core::Expr prefix(termface::core::Expr end) const;

    /// The difference of two prefixes, guarded against a reversed interval.
    termface::core::Expr as_prefix_difference() const;

    /// Increment from prefix(index) to prefix(index + 1), including out-of-bounds indices.
    termface::core::Expr contribution(const termface::core::Expr &index) const;

  private:
    Term(Kind kind, std::shared_ptr<termface::core::AppExpr> application)
        : _kind(kind), _application(std::move(application)) {}

    Kind _kind;
    std::shared_ptr<termface::core::AppExpr> _application;
  };

} // namespace tapis::aggregation
