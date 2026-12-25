//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/analysis/buckets.hh"

#include <deque>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include "tapis/aggregation/term.hh"
#include "tapis/bucket.hh"

namespace tapis::analysis {

  namespace tf = termface::core;

  namespace {

    //*-- BucketInference
    class BucketInference {
    public:
      explicit BucketInference(Problem &problem) : _problem(problem) {}

      //*- methods

      void run() {
        for(const auto &assertion: _problem.assertions()) { _visit(assertion.formula()); }
        _propagate();
        for(const auto &predicate: _problem.predicates()) {
          std::vector<BucketId> buckets;
          for(std::size_t i = 0; i < predicate.parameters().size(); ++i) {
            buckets.push_back(_bucket(_evidence[predicate.parameters()[i]], i));
          }
          _problem.set_parameter_buckets(predicate.symbol(), std::move(buckets));
        }
      }

    private:
      static constexpr unsigned index = 1;
      static constexpr unsigned data = 2;

      static BucketId _bucket(unsigned evidence, std::size_t position) {
        switch(evidence) {
          case index:
            return index_bucket;
          case data:
            return data_bucket;
          case index | data:
            return mixed_bucket(position);
          default:
            return ordinary_bucket;
        }
      }

      void _mark(const tf::Expr &expression, unsigned evidence) {
        if(!expression->is_literal()) { _evidence[expression] |= evidence; }
      }

      void _connect(const tf::Expr &left, const tf::Expr &right) {
        // A shared literal such as zero must never link unrelated parameters.
        if(left->is_literal() || right->is_literal()) { return; }
        _neighbors[left].push_back(right);
        _neighbors[right].push_back(left);
      }

      void _visit(const tf::Expr &expression) {
        if(!_visited.insert(expression).second) { return; }
        if(auto quantified = std::dynamic_pointer_cast<tf::QuantifiedExpr>(expression)) {
          // Separate scopes even when two binders reuse the same constant object.
          auto &context = expression->context();
          std::unordered_map<tf::Expr, tf::Expr> substitutions;
          for(const auto &variable: quantified->variables()) {
            substitutions.emplace(variable, context.fresh_constant("!bucket", variable->sort()));
          }
          _visit(context.substitute_free_constants(quantified->formula(), std::move(substitutions)));
        } else if(auto operation = std::dynamic_pointer_cast<tf::OpAppExpr>(expression)) {
          _visit_operation(operation);
          for(const auto &argument: operation->arguments()) { _visit(argument); }
        } else if(auto application = std::dynamic_pointer_cast<tf::UFAppExpr>(expression)) {
          const auto &arguments = application->arguments();
          if(auto term = aggregation::Term::match(application)) {
            _mark(term->lower(), index);
            _mark(term->upper(), index);
            if(auto target = term->counted_value()) { _mark(target, data); }
            _mark(application, data);
          } else if(auto predicate = _problem.find_predicate(application->uf())) {
            for(std::size_t i = 0; i < arguments.size(); ++i) { _connect(predicate->parameters().at(i), arguments[i]); }
          }
          for(const auto &argument: arguments) { _visit(argument); }
        }
      }

      void _visit_operation(const std::shared_ptr<tf::OpAppExpr> &operation) {
        const auto &arguments = operation->arguments();
        const auto &name = operation->$operator()->name();
        if(name == "select" || name == "SizedArray.select") {
          _mark(arguments[1], index);
          _mark(operation, data);
        } else if(name == "store" || name == "SizedArray.store") {
          _mark(arguments[1], index);
          _mark(arguments[2], data);
        } else if(name == "SizedArray.size") {
          _mark(operation, index);
        } else if(name == "SizedArray.sum" || name == "SizedArray.count") {
          _mark(arguments[1], index);
          _mark(arguments[2], index);
          if(name == "SizedArray.count") { _mark(arguments[3], data); }
          _mark(operation, data);
        } else if(name == "ite" && operation->sort()->is_int()) {
          // A guarded array read carries the role of its value branches.
          // The condition often refers to indices and is independent.
          _connect(operation, arguments[1]);
          _connect(operation, arguments[2]);
        } else if((name == "+" || name == "-") && operation->sort()->is_int()) {
          for(const auto &argument: arguments) { _connect(operation, argument); }
        } else if((name == "*" || name == "div" || name == "mod") && operation->sort()->is_int()) {
          // Only propagate through scaling when one operand is nonliteral.
          tf::Expr operand;
          for(const auto &argument: arguments) {
            if(argument->is_literal()) { continue; }
            if(operand) { return; }
            operand = argument;
          }
          if(operand) { _connect(operation, operand); }
        } else if(name == "=" || name == "<" || name == "<=" || name == ">" || name == ">=") {
          const auto &first = arguments.front();
          if(!first->sort()->is_array() && !first->sort()->is_sized_array()) {
            for(std::size_t i = 1; i < arguments.size(); ++i) { _connect(first, arguments[i]); }
          }
        }
      }

      void _propagate() {
        std::deque<tf::Expr> pending;
        for(const auto &[expression, evidence]: _evidence) { pending.push_back(expression); }
        // Each role can reach a given expression at most once.
        while(!pending.empty()) {
          auto current = pending.front();
          pending.pop_front();
          auto evidence = _evidence[current];
          for(const auto &neighbor: _neighbors[current]) {
            auto &known = _evidence[neighbor];
            if((known | evidence) != known) {
              known |= evidence;
              pending.push_back(neighbor);
            }
          }
        }
      }

      Problem &_problem;
      std::unordered_set<tf::Expr> _visited;
      std::unordered_map<tf::Expr, unsigned> _evidence;
      std::unordered_map<tf::Expr, std::vector<tf::Expr>> _neighbors;
    };

  } // namespace

  //*-- BucketAnalysis
  void BucketAnalysis::run(Problem &problem) const { BucketInference(problem).run(); }

} // namespace tapis::analysis
