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

    enum class Arrays {
      plain,
      sized
    };

    explicit Termface(termface::core::Context &context, BinderNames names = BinderNames::fresh,
                      Arrays arrays = Arrays::plain);

    //*- methods

    termface::core::Sort sort(const Type *type) const;

    termface::core::Expr encode(const Expr &expr);

    /// Free constants encountered during encoding, excluding local binders.
    std::vector<termface::core::Expr> free_constants() const;

    /// Includes clause-local SSA arrays that never appear in a predicate atom.
    std::vector<std::shared_ptr<VariableConstant>> free_arrays() const;

    Expr decode(const termface::core::Expr &expr, Context &context);

  private:
    struct Binding {
      std::shared_ptr<Constant> variable;
      termface::core::Expr symbol;
    };

    termface::core::Context &_context;
    BinderNames _names;
    Arrays _arrays;
    std::map<std::string, Binding> _symbols;

    //*- methods

    termface::core::Expr _encode(const Expr &expr, const std::vector<Binding> &scope);
  };

}
