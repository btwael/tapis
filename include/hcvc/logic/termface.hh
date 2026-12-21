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
    explicit Termface(termface::core::Context &context);

    //*- methods

    termface::core::Expr encode(const Expr &expr);

    Expr decode(const termface::core::Expr &expr, Context &context);

  private:
    struct Binding {
      std::shared_ptr<Constant> variable;
      termface::core::Expr symbol;
    };

    termface::core::Context &_context;
    std::map<std::string, Binding> _symbols;

    //*- methods

    termface::core::Sort _sort(const Type *type) const;

    termface::core::Expr _encode(const Expr &expr, const std::vector<Binding> &scope);
  };

}
