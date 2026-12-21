//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "hcvc/utils/to_smtlib.hh"

#include "hcvc/logic/printer.hh"

namespace hcvc {

  //*-- ToSMTLIB
  ToSMTLIB::ToSMTLIB(hcvc::ClauseSet &clauses)
      : _clauses(clauses) {}

  void ToSMTLIB::transform() {
    std::string result;
    result += "(set-logic HORN)\n";
    for(auto predicate: _clauses.predicates()) {
      result += "(declare-fun " + predicate->name() + " (";
      for(auto parameter: predicate->parameters()) {
        result += smtlib_sort(parameter->type()) + " ";
      }
      result += ") Bool)\n";
    }
    for(auto clause: _clauses.to_set()) {
      auto formula = clause->to_formula();
      auto constant_set = get_free_constants(formula);
      std::vector<Expr> constants(constant_set.begin(), constant_set.end());
      auto c = QuantifiedFormula::create(Quantifier::ForAll, constants, formula, clause->context());
      result += "(assert " + to_string(c) + ")\n";
    }
    result += "(check-sat)\n";
    std::cout << result;
  }

}
