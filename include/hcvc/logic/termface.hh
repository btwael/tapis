//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>
#include "hcvc/logic/term.hh"
#include "termface/core/context.hh"

namespace hcvc {

  //*-- Termface
  /// Use one translator for a query, its model and any quantifier elimination results.
  class Termface {
  public:
    enum class BinderNames {
      fresh,
      source
    };

    explicit Termface(termface::core::Context &context, BinderNames names = BinderNames::fresh);

    //*- methods

    termface::core::Sort sort(const Type *type) const;

    termface::core::Expr encode(const Expr &expr);

    /// Free constants encountered during encoding, excluding local binders.
    std::vector<termface::core::Expr> free_constants() const;

    Expr decode(const termface::core::Expr &expr, Context &context);

  private:
    struct Binding {
      std::shared_ptr<Constant> variable;
      termface::core::Expr symbol;
    };

    termface::core::Context &_context;
    BinderNames _names;
    std::map<std::string, Binding> _symbols;

    //*- methods

    termface::core::Expr _encode(const Expr &expr, const std::vector<Binding> &scope);
  };

}
