//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/pass.hh"

#include <stdexcept>
#include <utility>
#include "termface/core/visitor.hh"

namespace tapis {

  namespace tf = termface::core;

  namespace {

    //*-- TheoryCollector
    class TheoryCollector: public tf::ExprVisitor {
    public:
      explicit TheoryCollector(std::set<Theory> &theories)
          : _theories(theories) {}

      //*- methods

      void collect(const tf::Sort &sort) {
        if(sort->is_bool()) {
          _theories.insert(Theory::boolean);
        } else if(sort->is_int()) {
          _theories.insert(Theory::integer);
        } else if(auto array = std::dynamic_pointer_cast<tf::ArraySort>(sort)) {
          _theories.insert(Theory::array);
          collect(array->index());
          collect(array->element());
        } else if(auto array = std::dynamic_pointer_cast<tf::SizedArraySort>(sort)) {
          _theories.insert(Theory::array);
          _theories.insert(Theory::integer);
          collect(array->element());
        }
      }

      void visit(const tf::ExprR &expression) override {
        collect(expression.sort());
      }

      void visit(const tf::AppExpr &application) override {
        collect(application.sort());
        for(const auto &argument: application.arguments()) {
          argument->accept(*this);
        }
      }

      void visit(const tf::QuantifiedExpr &quantified) override {
        for(const auto &variable: quantified.variables()) {
          collect(variable->sort());
        }
        quantified.formula()->accept(*this);
      }

    private:
      std::set<Theory> &_theories;
    };

  }

  //*-- ProblemAnalysis
  void ProblemAnalysis::run(Problem &problem) const {
    ProblemInfo info;
    TheoryCollector collector(info.theories);
    for(const auto &predicate: problem.predicates()) {
      info.theories.insert(Theory::boolean);
      for(const auto &parameter: predicate.parameters()) {
        collector.collect(parameter->sort());
      }
    }
    for(const auto &assertion: problem.assertions()) {
      assertion.formula()->accept(collector);
      const auto &clause = assertion.chc();
      if(!clause) {
        info.is_chc = false;
        info.is_linear = false;
        continue;
      }
      info.is_linear = info.is_linear && clause->is_linear();
      if(clause->is_query()) {
        ++info.queries;
      } else if(clause->is_fact()) {
        ++info.facts;
      } else {
        ++info.rules;
      }
    }
    problem.set_info(std::move(info));
  }

}
