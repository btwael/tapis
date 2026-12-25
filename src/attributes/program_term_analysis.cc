//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/attributes/program_term_analysis.hh"

#include <algorithm>
#include <charconv>
#include <iostream>
#include <limits>
#include <memory>
#include <set>
#include <unordered_map>
#include "termface/solvers/z3/solver.hh"
#include "tapis/options.hh"
#include "tapis/attributes/attribute.hh"
#include "tapis/quantifier.hh"

namespace tapis::attributes {

  namespace {

    using Substitutions = std::unordered_map<tf::Expr, tf::Expr>;
    using Terms = std::vector<tf::Expr>;

    bool is_comparison(const std::string &name) {
      return name == "=" || name == "<" || name == "<=" || name == ">" || name == ">=";
    }

  } // namespace

  //*-- ProgramTermAnalysis::Collector
  class ProgramTermAnalysis::Collector {
  public:
    explicit Collector(ProgramTermAnalysis &analysis) : _analysis(analysis) {}

    //*- methods

    unsigned long analyze(const Problem &problem) {
      for(const auto &assertion: problem.assertions()) {
        if(!assertion.chc()) { continue; }
        const auto &clause = *assertion.chc();
        _query = clause.is_query() && std::any_of(clause.variables.begin(), clause.variables.end(),
                                                  [](const auto &parameter) { return parameter->sort()->is_array(); });
        _bindings.clear();
        _data_variables.clear();
        for(const auto &atom: clause.body) { _bind(problem, atom); }
        if(!clause.is_query()) { _bind(problem, clause.head); }
        _visit(clause.guard);
      }
      return _max_literal > 0 ? _max_literal + 1 : 0;
    }

  private:
    // Keep a separate renaming for every occurrence, even in a recursive rule.
    void _bind(const Problem &problem, const tf::Expr &atom) {
      const auto &predicate = problem.predicate_of(atom);
      const auto &arguments = arguments_of(atom);
      auto &binding = _bindings.emplace_back(&predicate, Substitutions{}).second;
      for(std::size_t i = 0; i < arguments.size(); ++i) {
        if(arguments[i]->is_constant()) {
          binding.emplace(arguments[i], predicate.parameters()[i]);
          if(predicate.parameter_buckets()[i] == data_bucket) { _data_variables.insert(arguments[i]); }
        }
      }
    }

    // Suppress i' = i + c when both variables occupy the same predicate position.
    bool _is_increment(const tf::Expr &target, const tf::Expr &expression) const {
      auto sum = std::dynamic_pointer_cast<tf::OpAppExpr>(expression);
      if(!target->is_constant() || !sum || sum->$operator() != target->context().Int.operators.add.get() ||
         sum->arguments().size() != 2) {
        return false;
      }
      auto left = sum->arguments()[0], right = sum->arguments()[1];
      if(left->is_literal()) { std::swap(left, right); }
      if(!left->is_constant() || !right->is_literal()) { return false; }
      if(left == target) { return true; }
      for(const auto &[predicate, binding]: _bindings) {
        auto next = binding.find(target);
        if(next == binding.end()) { continue; }
        for(const auto &[other, previous]: _bindings) {
          auto current = previous.find(left);
          if(other == predicate && current != previous.end() && current->second == next->second) { return true; }
        }
      }
      return false;
    }

    bool _is_bound(const tf::Expr &term) const { return std::find(_bound.begin(), _bound.end(), term) != _bound.end(); }

    tf::Expr _pattern(const tf::Expr &term, TermPattern &pattern) const {
      auto &context = term->context();
      if(term->is_literal()) { return term; }
      if(!term->sort()->is_int()) { return nullptr; }
      if(term->is_constant()) {
        // A bound loop index is a placeholder too. Substituting zero here
        // would turn comparisons involving the index into constant tests.
        return pattern.parameter(context, _data_variables.count(term));
      }
      auto operation = std::dynamic_pointer_cast<tf::OpAppExpr>(term);
      if(!operation) { return nullptr; }
      if(operation->$operator() == context.Array.operators.select.get() ||
         operation->$operator() == context.SizedArray.operators.select.get()) {
        return pattern.parameter(context, true);
      }
      // Length equations inserted by the frontend are structural facts.
      // The size is already available as an index dimension in the view.
      if(operation->$operator() == context.SizedArray.operators.size.get()) { return nullptr; }
      Terms arguments;
      for(const auto &argument: operation->arguments()) {
        auto translated = _pattern(argument, pattern);
        if(!translated) { return nullptr; }
        arguments.push_back(translated);
      }
      return context.apply(*operation->$operator(), std::move(arguments));
    }

    void _add_pattern(const tf::OpAppExpr &operation) {
      auto &context = operation.context();
      const auto &args = operation.arguments();
      TermPattern pattern;
      if(operation.$operator() == context.Array.operators.store.get() ||
         operation.$operator() == context.SizedArray.operators.store.get()) {
        if(!args[2]->sort()->is_int()) { return; }
        if(args[2]->is_literal()) { _analysis._stored_integers.push_back(args[2]); }
        auto data = pattern.parameter(context, true);
        if(auto value = _pattern(args[2], pattern)) { pattern.formula = context.eq(data, value); }
      } else if(is_comparison(operation.$operator()->name()) && args.front()->sort()->is_int()) {
        Terms arguments;
        for(const auto &argument: args) {
          auto translated = _pattern(argument, pattern);
          if(!translated) { return; }
          arguments.push_back(translated);
        }
        pattern.formula = context.apply(*operation.$operator(), std::move(arguments));
      }
      if(pattern.formula) { _analysis._patterns.push_back(std::move(pattern)); }
    }

    void _add_index(const tf::Expr &index) {
      if(index->is_constant() || !index->sort()->is_int()) { return; }
      auto &context = index->context();
      if(context.free_variables(index).empty()) {
        _analysis._indices.emplace_back(nullptr, index);
        return;
      }
      for(const auto &[predicate, binding]: _bindings) {
        auto term = context.substitute_free_constants(index, binding);
        if(term != index) { _analysis._indices.emplace_back(predicate, term); }
      }
    }

    // Native arrays have no implicit range. Keep comparisons from a
    // quantified query as candidate tests, never as domain restrictions.
    void _add_guard(const tf::Expr &test) {
      auto &context = test->context();
      tf::Expr index;
      for(const auto &variable: context.free_variables(test)) {
        if(!variable->sort()->is_int()) { return; }
        if(!_is_bound(variable)) { continue; }
        if(index) { return; }
        index = variable;
      }
      if(!index) { return; }
      for(const auto &[predicate, binding]: _bindings) {
        const auto &parameters = predicate->parameters();
        if(std::none_of(parameters.begin(), parameters.end(), [](const auto &p) { return p->sort()->is_array(); })) {
          continue;
        }
        _analysis._index_guards[predicate].emplace_back(index, context.substitute_free_constants(test, binding));
      }
    }

    void _add_property(const tf::OpAppExpr &first, const tf::OpAppExpr &second) {
      const auto &a = first.arguments(), &b = second.arguments();
      if(_is_bound(a[1]) && _is_bound(b[1])) { return; }
      auto &context = first.context();
      for(const auto &[predicate, binding]: _bindings) {
        if(!binding.count(a[0]) || !binding.count(b[0])) { continue; }
        _analysis._properties[predicate].push_back({_bound, binding.at(a[0]),
                                                    context.substitute_free_constants(a[1], binding), binding.at(b[0]),
                                                    context.substitute_free_constants(b[1], binding)});
      }
    }

    void _visit(const tf::Expr &term) {
      if(auto literal = std::dynamic_pointer_cast<tf::Literal>(term)) {
        if(literal->is_int()) {
          auto text = std::static_pointer_cast<tf::IntValue>(literal->value())->value();
          long value;
          auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
          if(parsed.ec == std::errc{} && value < std::numeric_limits<long>::max()) {
            _max_literal = std::max(_max_literal, value);
          }
        }
        return;
      }
      if(auto quantified = std::dynamic_pointer_cast<tf::QuantifiedExpr>(term)) {
        auto scope = _bound.size();
        auto accesses = _accesses.size();
        Substitutions fresh;
        for(const auto &variable: quantified->variables()) {
          _bound.push_back(term->context().fresh_constant("!bound", variable->sort()));
          fresh.emplace(variable, _bound.back());
        }
        _visit(term->context().substitute_free_constants(quantified->formula(), std::move(fresh)));
        _accesses.resize(accesses);
        _bound.resize(scope);
        return;
      }
      auto operation = std::dynamic_pointer_cast<tf::OpAppExpr>(term);
      if(!operation) { return; }
      const auto &args = operation->arguments();
      const auto &name = operation->$operator()->name();
      if(name == "=" && args.size() == 2 && (_is_increment(args[0], args[1]) || _is_increment(args[1], args[0]))) {
        return;
      }

      auto start = _accesses.size();
      for(const auto &argument: args) { _visit(argument); }
      bool read = name == "select" || name == "SizedArray.select";
      if(read || name == "store" || name == "SizedArray.store") { _add_index(args[1]); }
      if(!_bound.empty() && get_options().ice.learner.attr_from_spec) {
        if(_query && is_comparison(name) && args.front()->sort()->is_int()) { _add_guard(term); }
        if(read) {
          _accesses.push_back(operation);
        } else if(is_comparison(name) && _accesses.size() >= start + 2) {
          _add_property(*_accesses[start], *_accesses[start + 1]);
          _accesses.resize(start);
        }
      }
      if(get_options().ice.learner.attr_from_program) { _add_pattern(*operation); }
    }

    ProgramTermAnalysis &_analysis;
    std::vector<std::pair<const Predicate *, Substitutions>> _bindings;
    std::set<tf::Expr> _data_variables;
    bool _query = false;
    long _max_literal = 0;
    Terms _bound;
    std::vector<std::shared_ptr<tf::OpAppExpr>> _accesses;
  };

  //*-- ProgramTermAnalysis
  ProgramTermAnalysis::ProgramTermAnalysis(const Problem &problem) {
    _initial_value_bound = Collector(*this).analyze(problem);
  }

  ProgramTermAnalysis::Projection ProgramTermAnalysis::project(const Predicate *predicate, const LearningView &view,
                                                               const QuantifierManager &manager) const {
    Projection result;
    if(auto it = _index_guards.find(predicate); it != _index_guards.end()) {
      for(const auto &[variable, test]: it->second) {
        for(auto index: manager.quantifiers(predicate)) {
          if(index->length) { continue; }
          auto guard = manager.context().substitute_free_constants(test, {{variable, index->quantifier}});
          if(auto projected = project_term(view, guard)) { result.properties.push_back(*projected); }
        }
      }
    }
    for(const auto &[owner, term]: _indices) {
      if(owner && owner != predicate) { continue; }
      if(auto projected = project_term(view, term)) { result.indices.push_back(*projected); }
    }

    auto properties = _properties.find(predicate);
    if(properties == _properties.end()) { return result; }
    auto &context = manager.context();
    termface::solvers::z3::Solver solver(context);
    for(const auto &property: properties->second) {
      for(const auto *first: manager.quantifiers(predicate)) {
        if(first->array != property.array1) { continue; }
        for(const auto *second: manager.quantifiers(predicate)) {
          if(second->array != property.array2) { continue; }
          auto relation = context.And(context.eq(first->quantifier, property.index1),
                                      context.eq(second->quantifier, property.index2));
          tf::Expr constraint;
          try {
            constraint = solver.qe(context.exists(property.variables, relation));
          } catch(const std::logic_error &error) {
            std::cerr << "Skipping unsupported attribute projection (" << error.what() << ")\n";
            continue;
          } catch(const std::runtime_error &error) {
            std::cerr << "Skipping failed attribute projection (" << error.what() << ")\n";
            continue;
          }
          if(auto projected = project_term(view, constraint)) { result.properties.push_back(*projected); }
        }
      }
    }
    return result;
  }

} // namespace tapis::attributes
