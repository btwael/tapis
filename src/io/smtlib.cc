//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/io/smtlib.hh"

#include <algorithm>
#include <ostream>
#include <stdexcept>
#include <string_view>
#include <unordered_set>
#include "aggregate_definition.hh"
#include "tapis/io/array_lowering.hh"
#include "tapis/problem.hh"
#include "termface/core/printer.hh"

namespace tapis {

  namespace tf = termface::core;

  //*-- AggregateDefinition
  std::string io::AggregateDefinition::name() const {
    std::string base = kind == Kind::count ? "!count" : "!sum";
    return base + (form == Form::prefix ? ".prefix" : ".interval");
  }

  std::string io::AggregateDefinition::definition(const std::string &symbol) const {
    bool count = kind == Kind::count, interval = form == Form::interval;
    std::string result = "(define-fun-rec " + symbol + " ((a (Array Int Int)) ";
    if(interval) { result += "(l Int) "; }
    result += "(n Int)";
    if(count) { result += " (v Int)"; }
    result += ") Int (ite (<= n ";
    result += interval ? "l" : "0";
    result += ") 0 (let ((i (- n 1))) (+ (" + symbol + " a ";
    result += interval ? "l i" : "i";
    result += count ? " v) (ite (= (select a i) v) 1 0)" : ") (select a i)";
    return result + "))))";
  }

  namespace {

    //*-- SMTLIBPrinter
    /// Retain the frontend's quoted SSA names and print SMT-LIB integer literals.
    class SMTLIBPrinter: public tf::Printer {
    public:
      SMTLIBPrinter(const Problem &problem, ArrayLowering &lowering, std::ostream &out) : tf::Printer(out), _out(out) {
        for(const auto &predicate: problem.predicates()) {
          _predicates.insert(lowering.lower(predicate.symbol()).get());
        }
      }

      //*- methods

      using tf::Printer::visit;

      void visit(const tf::Constant &constant) override {
        const auto &name = constant.name();
        static constexpr std::string_view simple =
                "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789~!@$%^&*_-+=<>.?/";
        if(name.find_first_of("|\\") != std::string::npos) {
          throw std::invalid_argument("Invalid SMT-LIB identifier " + name);
        }
        static const std::unordered_set<std::string> reserved = {"!",           "_",       "as",    "let",    "exists",
                                                                 "forall",      "match",   "par",   "BINARY", "DECIMAL",
                                                                 "HEXADECIMAL", "NUMERAL", "STRING"};
        if(name.empty() || reserved.contains(name) || (name.front() >= '0' && name.front() <= '9') ||
           name.find_first_not_of(simple) != std::string::npos ||
           (!_predicates.contains(&constant) && name.find('@') != std::string::npos)) {
          _out << '|' << name << '|';
        } else {
          _out << name;
        }
      }

      void visit(const tf::Literal &literal) override {
        auto value = literal.value()->to_string();
        if(literal.sort()->is_int() && value.starts_with('-')) {
          _out << "(- " << value.substr(1) << ')';
        } else {
          _out << value;
        }
      }

      void visit(const tf::OpAppExpr &application) override {
        if(application.$operator()->name() == "const-array") {
          _out << "((as const ";
          print(application.sort());
          _out << ") ";
          print(application.arguments().at(0));
          _out << ')';
          return;
        }
        tf::Printer::visit(application);
      }

      void visit(const tf::QuantifiedExpr &quantified) override {
        if(quantified.variables().empty()) {
          print(quantified.formula());
          return;
        }
        _out << (quantified.quantifier() == tf::Quantifier::forall ? "(forall (" : "(exists (");
        for(const auto &variable: quantified.variables()) {
          _out << '(';
          print(variable);
          _out << ' ';
          print(variable->sort());
          _out << ')';
        }
        _out << ") ";
        print(quantified.formula());
        _out << ')';
      }

    private:
      std::ostream &_out;
      std::unordered_set<const tf::ExprR *> _predicates;
    };

  } // namespace

  //*-- write_smtlib()
  void write_smtlib(const Problem &problem, std::ostream &out) {
    ArrayLowering::Prefixes prefixes;
    ArrayLowering lowering(problem.context(), &prefixes);
    for(const auto &assertion: problem.assertions()) {
      if(!assertion.chc()) { throw std::invalid_argument("HORN export requires a CHC for each assertion"); }
      for(const auto &variable: assertion.chc()->variables) { lowering.reserve(variable); }
    }
    SMTLIBPrinter printer(problem, lowering, out);
    out << "(set-logic HORN)\n";
    for(const auto &predicate: problem.predicates()) {
      out << "(declare-fun ";
      auto symbol = lowering.lower(predicate.symbol());
      printer.print(symbol);
      out << " (";
      if(auto function = std::dynamic_pointer_cast<tf::UFSort>(symbol->sort())) {
        for(const auto &sort: function->domain()) {
          printer.print(sort);
          out << ' ';
        }
      }
      out << ") Bool)\n";
    }
    // Discover the prefix functions actually used before printing their applications.
    std::vector<tf::Expr> formulas;
    formulas.reserve(problem.assertions().size());
    for(const auto &assertion: problem.assertions()) { formulas.push_back(lowering.lower(assertion.formula())); }
    using Kind = io::AggregateDefinition::Kind;
    using Form = io::AggregateDefinition::Form;
    auto define = [&](const tf::Expr &symbol, io::AggregateDefinition function) {
      if(symbol) { out << function.definition(std::static_pointer_cast<tf::Constant>(symbol)->name()) << '\n'; }
    };
    define(prefixes.sum, {Kind::sum, Form::prefix});
    define(prefixes.count, {Kind::count, Form::prefix});
    define(prefixes.interval_sum, {Kind::sum, Form::interval});
    define(prefixes.interval_count, {Kind::count, Form::interval});
    for(const auto &formula: formulas) {
      out << "(assert ";
      printer.print(formula);
      out << ")\n";
    }
    out << "(check-sat)\n";
  }

  //*-- print_problem_info()
  void print_problem_info(const Problem &problem, std::ostream &out) {
    out << "Predicates: " << problem.predicates().size() << '\n';
    out << "Assertions: " << problem.assertions().size() << '\n';
    if(const auto &info = problem.info()) {
      out << "CHC: " << (info->is_chc ? "yes" : "no") << '\n';
      if(info->is_chc) {
        out << "Linear: " << (info->is_linear ? "yes" : "no") << '\n';
        out << "Facts: " << info->facts << "\nRules: " << info->rules << "\nQueries: " << info->queries << '\n';
      }
      out << "Theories:";
      for(auto theory: info->theories) {
        switch(theory) {
          case Theory::boolean:
            out << " Bool";
            break;
          case Theory::integer:
            out << " Int";
            break;
          case Theory::array:
            out << " Array";
            break;
        }
      }
      out << '\n';
    }

    std::vector<const Predicate *> predicates;
    for(const auto &predicate: problem.predicates()) { predicates.push_back(&predicate); }
    std::sort(predicates.begin(), predicates.end(), [](auto a, auto b) { return a->name() < b->name(); });
    for(auto predicate: predicates) {
      out << predicate->name() << '(';
      const auto &parameters = predicate->parameters();
      for(std::size_t i = 0; i < parameters.size(); ++i) {
        if(i > 0) { out << ", "; }
        const auto &info = predicate->parameter_info(i);
        if(!info.name.empty()) { out << info.name << ": "; }
        out << problem.context().to_string(parameters[i]->sort());
        if(parameters[i]->sort()->is_int()) {
          out << " [bucket=" << predicate->parameter_buckets()[i] << ", source-data=" << (info.is_data ? "yes" : "no")
              << ']';
        }
      }
      out << ")\n";
    }
  }

} // namespace tapis
