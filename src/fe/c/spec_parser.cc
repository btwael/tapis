//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "spec_parser.hh"

#include <stdexcept>
#include <map>
#include <vector>
#include "sexpresso.hpp"
#include "expr_compiler.hh"
#include "symbolic_store.hh"

namespace tapis::fe::c {

  namespace {

    //*-- SpecParser
    class SpecParser {
    public:
      SpecParser(const SymbolicStore &store, tf::Context &context)
          : _store(store), _context(context) {}

      //*- methods

      Expr parse(const sexpresso::Sexp &node, const std::map<std::string, Expr> &scope) const {
        if(node.isString()) {
          return parse_atom(node.value.str, scope);
        }

        const auto &items = node.value.sexp;
        if(items.size() == 1) {
          return parse(items.front(), scope);
        }
        if(items.empty() || !items.front().isString()) {
          throw std::invalid_argument("Expected an operator in specification string.");
        }

        const auto &op = items.front().value.str;
        if(op == "forall" || op == "exists") {
          if(items.size() != 3 || !items[1].isSexp()) {
            throw std::invalid_argument("Invalid quantifier in specification string.");
          }
          auto inner_scope = scope;
          std::vector<Expr> variables;
          for(const auto &binding: items[1].value.sexp) {
            if(!binding.isSexp()) {
              throw std::invalid_argument("Expected a quantifier binding in specification string.");
            }
            const auto &pair = binding.value.sexp;
            if(pair.size() != 2 || !pair[0].isString() || !pair[1].isString() || pair[1].value.str != "Int") {
              throw std::invalid_argument("Expected an integer variable in specification string.");
            }
            const auto &name = pair[0].value.str;
            // Specification names can contain the characters reserved for
            // SSA versions and temporaries. Keep those binders disjoint.
            auto variable = name.find_first_of("@!") == std::string::npos
                            ? _context.Int.constant(name)
                            : _context.fresh_constant("!bound", _context.Int.sort());
            inner_scope[name] = variable;
            variables.push_back(variable);
          }
          auto body = parse(items[2], inner_scope);
          if(variables.empty()) return body;
          return op == "forall" ? _context.forall(std::move(variables), body)
                                : _context.exists(std::move(variables), body);
        }

        std::vector<Expr> arguments;
        for(std::size_t i = 1; i < items.size(); i++) {
          arguments.push_back(parse(items[i], scope));
        }
        auto term = apply_operator(_context, op, std::move(arguments));
        if(!term) {
          throw std::invalid_argument("Unknown operator '" + op + "' in specification string.");
        }
        return term;
      }

    private:
      const SymbolicStore &_store;
      tf::Context &_context;

      //*- methods

      Expr parse_atom(const std::string &value, const std::map<std::string, Expr> &scope) const {
        if(value == "true") {
          return _context.Bool.True();
        }
        if(value == "false") {
          return _context.Bool.False();
        }
        if(!value.empty() && value.find_first_not_of("0123456789") == std::string::npos) {
          return _context.Int.value(value)->expr();
        }
        if(auto it = scope.find(value); it != scope.end()) {
          return it->second;
        }
        if(auto symbol = _store.lookup(value)) {
          return symbol;
        }
        throw std::invalid_argument("Unknown identifier '" + value + "' in specification string.");
      }
    };

  }

  Expr parse_specification(const std::string &text, const SymbolicStore &store, tf::Context &context) {
    return SpecParser(store, context).parse(sexpresso::parse(text), {});
  }

}
