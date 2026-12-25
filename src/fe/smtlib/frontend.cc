//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/fe/smtlib/frontend.hh"

#include <fstream>
#include <iterator>
#include <stdexcept>
#include <utility>
#include <variant>
#include "aggregates.hh"
#include "clauses.hh"
#include "termface/smtlib/parser.hh"

namespace tapis::fe::smtlib {

  namespace tf = termface::core;
  namespace smt = termface::smtlib;

  namespace {

    void check_sort(const tf::Sort &sort, const smt::SourceSpan &span) {
      if(sort->is_bool() || sort->is_int()) { return; }
      if(auto array = std::dynamic_pointer_cast<tf::ArraySort>(sort)) {
        auto element = array->element();
        if(array->index()->is_int() && (element->is_int() || element->is_bool())) { return; }
      }
      throw smt::InterpretationError("Expected Bool, Int, (Array Int Int) or (Array Int Bool)", span);
    }

    //*-- Interpreter
    class Interpreter final: public smt::Interpreter {
    public:
      using smt::Interpreter::Interpreter;

      //*- methods

      Problem read(const smt::Script &script) {
        for(const auto &command: script.commands) {
          if(_checked && !std::holds_alternative<smt::Exit>(command.value)) {
            throw smt::InterpretationError("Expected a single final check-sat", command.span);
          }
          _aggregates.interpret(*this, command);
        }

        // A pop or reset can remove a declaration and allow its name to be reused.
        std::vector<tf::Expr> symbols;
        for(const auto &[name, symbol]: _declarations) {
          auto binding = environment().find_function(name);
          if(binding && binding->symbol == symbol) { symbols.push_back(symbol); }
        }
        auto clauses = assertions();
        for(auto &assertion: clauses) { assertion.formula = _aggregates.translate(assertion.formula); }
        return make_problem(context(), symbols, clauses);
      }

    private:
      bool _checked = false;
      Aggregates _aggregates;
      std::vector<std::pair<std::string, tf::Expr>> _declarations;

      //*- methods

      void declare(const smt::FunctionBinding &binding) {
        if(!binding.range->is_bool()) {
          throw smt::InterpretationError("Expected a Boolean predicate declaration", binding.name.span);
        }
        _declarations.emplace_back(binding.name.text, binding.symbol);
      }

      void on_declare_const(const smt::DeclareConst &, const smt::FunctionBinding &binding) override {
        declare(binding);
      }

      void on_declare_fun(const smt::DeclareFun &, const smt::FunctionBinding &binding) override {
        if(!_aggregates.declaring()) { declare(binding); }
      }

      void on_sort(const smt::Sort &syntax, const tf::Sort &sort) override { check_sort(sort, syntax.span); }

      void on_term(const smt::Term &syntax, const tf::Expr &term) override { check_sort(term->sort(), syntax->span); }

      void on_check_sat(const smt::CheckSat &) override { _checked = true; }
    };

  } // namespace

  //*-- parse()
  Problem parse(tf::Context &context, std::string source, const std::string &filename) {
    return Interpreter(context).read(smt::parse_script(std::move(source), filename));
  }

  Problem parse_file(tf::Context &context, const std::string &filename) {
    std::ifstream input(filename);
    if(!input) { throw std::runtime_error("Could not open " + filename); }
    return parse(context, {std::istreambuf_iterator<char>(input), {}}, filename);
  }

} // namespace tapis::fe::smtlib
