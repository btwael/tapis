//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "spec_parser.hh"

#include <cstdlib>
#include <iostream>
#include <map>
#include <vector>
#include "sexpresso.hpp"
#include "hcvc/context.hh"
#include "symbolic_store.hh"

namespace hcvc::fe::c {

  namespace {

    //*-- SpecParser
    class SpecParser {
    public:
      SpecParser(const SymbolicStore &store, hcvc::Context &context)
          : _store(store), _context(context) {}

      //*- methods

      hcvc::Expr parse(const sexpresso::Sexp &node, const std::map<std::string, hcvc::Expr> &scope) const {
        if(node.isString()) {
          return parse_atom(node.value.str, scope);
        }

        const auto &items = node.value.sexp;
        if(items.size() == 1) {
          return parse(items.front(), scope);
        }
        if(items.empty() || !items.front().isString()) {
          std::cerr << "Error: Expected an operator in specification string." << std::endl;
          std::exit(1);
        }

        const auto &op = items.front().value.str;
        if(op == "forall" || op == "exists") {
          if(items.size() != 3 || !items[1].isSexp()) {
            std::cerr << "Error: Invalid quantifier in specification string." << std::endl;
            std::exit(1);
          }
          auto inner_scope = scope;
          std::vector<hcvc::Expr> variables;
          for(const auto &binding: items[1].value.sexp) {
            if(!binding.isSexp()) {
              std::cerr << "Error: Expected a quantifier binding in specification string." << std::endl;
              std::exit(1);
            }
            const auto &pair = binding.value.sexp;
            if(pair.size() != 2 || !pair[0].isString() || !pair[1].isString() || pair[1].value.str != "Int") {
              std::cerr << "Error: Expected an integer variable in specification string." << std::endl;
              std::exit(1);
            }
            const auto &name = pair[0].value.str;
            auto variable = hcvc::Constant::create(name, _context.type_manager().int_type(), _context);
            inner_scope[name] = variable;
            variables.push_back(variable);
          }
          auto kind = op == "forall" ? hcvc::Quantifier::ForAll : hcvc::Quantifier::Exists;
          return hcvc::QuantifiedFormula::create(kind, variables, parse(items[2], inner_scope), _context);
        }

        std::vector<hcvc::Expr> arguments;
        for(std::size_t i = 1; i < items.size(); i++) {
          arguments.push_back(parse(items[i], scope));
        }
        return _context.apply(op, arguments);
      }

    private:
      const SymbolicStore &_store;
      hcvc::Context &_context;

      //*- methods

      hcvc::Expr parse_atom(const std::string &value, const std::map<std::string, hcvc::Expr> &scope) const {
        if(value == "true") {
          return _context.get_true();
        }
        if(value == "false") {
          return _context.get_false();
        }
        if(!value.empty() && value.find_first_not_of("0123456789") == std::string::npos) {
          return hcvc::IntegerLiteral::get(value, _context.type_manager().int_type(), _context);
        }
        if(auto it = scope.find(value); it != scope.end()) {
          return it->second;
        }
        if(auto symbol = _store.lookup(value)) {
          return symbol;
        }
        std::cerr << "Error: Unknown identifier '" << value << "' in specification string." << std::endl;
        std::exit(1);
      }
    };

  }

  hcvc::Expr parse_specification(const std::string &text, const SymbolicStore &store, hcvc::Context &context) {
    return SpecParser(store, context).parse(sexpresso::parse(text), {});
  }

}
