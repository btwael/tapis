//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/attributes/attribute_synthesizer.hh"

#include <algorithm>
#include <charconv>
#include <iostream>
#include <limits>
#include <set>
#include <utility>
#include "termface/solvers/z3/solver.hh"

namespace tapis::HornICE::qdt {

  namespace {

    using Substitutions = std::unordered_map<tf::Expr, tf::Expr>;
    using Terms = std::vector<tf::Expr>;

    //*-- TermPattern
    /// Each occurrence gets its own placeholder, including repeated reads of the same array.
    struct TermPattern {
      Terms indices;
      Terms data;
      tf::Expr formula;

      tf::Expr parameter(tf::Context &context, bool is_data) {
        auto variable = context.fresh_constant(is_data ? "!pd" : "!pi", context.Int.sort());
        (is_data ? data : indices).push_back(variable);
        return variable;
      }
    };

    //*-- PropertyAccess
    struct PropertyAccess {
      Terms variables;
      tf::Expr array1, index1;
      tf::Expr array2, index2;
    };

    bool is_comparison(const std::string &name) {
      return name == "=" || name == "<" || name == "<=" || name == ">" || name == ">=";
    }

    //*-- ProgramTermAnalyzer
    class ProgramTermAnalyzer {
    public:
      //*- methods

      unsigned long analyze(const Problem &problem) {
        for(const auto &assertion: problem.assertions()) {
          if(!assertion.chc()) { continue; }
          const auto &clause = *assertion.chc();
          _bindings.clear();
          _data_variables.clear();
          for(const auto &atom: clause.body) { _bind(problem, atom); }
          if(!clause.is_query()) { _bind(problem, clause.head); }
          _visit(clause.guard);
        }
        return _max_literal > 0 ? _max_literal + 1 : 0;
      }

      Terms indices(const Predicate *predicate, const LearningView &view) const {
        Terms result;
        for(const auto &[owner, term]: _indices) {
          if(owner && owner != predicate) { continue; }
          if(auto projected = project_term(view, term)) { result.push_back(*projected); }
        }
        return result;
      }

      void add_properties(const Predicate *predicate, const LearningView &view, QuantifierManager &quantifiers,
                          AttributeManager &manager) const {
        auto properties = _properties.find(predicate);
        if(properties == _properties.end()) { return; }
        auto &context = quantifiers.context();
        termface::solvers::z3::Solver solver(context);
        for(const auto &property: properties->second) {
          for(const auto *first: quantifiers.quantifiers(predicate)) {
            if(first->array != property.array1) { continue; }
            for(const auto *second: quantifiers.quantifiers(predicate)) {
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
              if(auto projected = project_term(view, constraint)) { manager.get_attribute(predicate, *projected); }
            }
          }
        }
      }

      std::vector<TermPattern> patterns;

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

      bool _is_bound(const tf::Expr &term) const {
        return std::find(_bound.begin(), _bound.end(), term) != _bound.end();
      }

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
        if(pattern.formula) { patterns.push_back(std::move(pattern)); }
      }

      void _add_index(const tf::Expr &index) {
        if(index->is_constant() || !index->sort()->is_int()) { return; }
        auto &context = index->context();
        if(context.free_variables(index).empty()) {
          _indices.emplace_back(nullptr, index);
          return;
        }
        for(const auto &[predicate, binding]: _bindings) {
          auto term = context.substitute_free_constants(index, binding);
          if(term != index) { _indices.emplace_back(predicate, term); }
        }
      }

      void _add_property(const tf::OpAppExpr &first, const tf::OpAppExpr &second) {
        const auto &a = first.arguments(), &b = second.arguments();
        if(_is_bound(a[1]) && _is_bound(b[1])) { return; }
        auto &context = first.context();
        for(const auto &[predicate, binding]: _bindings) {
          if(!binding.count(a[0]) || !binding.count(b[0])) { continue; }
          _properties[predicate].push_back({_bound, binding.at(a[0]), context.substitute_free_constants(a[1], binding),
                                            binding.at(b[0]), context.substitute_free_constants(b[1], binding)});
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
          if(read) {
            _accesses.push_back(operation);
          } else if(is_comparison(name) && _accesses.size() >= start + 2) {
            _add_property(*_accesses[start], *_accesses[start + 1]);
            _accesses.resize(start);
          }
        }
        if(get_options().ice.learner.attr_from_program) { _add_pattern(*operation); }
      }

      std::vector<std::pair<const Predicate *, Substitutions>> _bindings;
      std::set<tf::Expr> _data_variables;
      long _max_literal = 0;
      Terms _bound;
      std::vector<std::shared_ptr<tf::OpAppExpr>> _accesses;
      std::vector<std::pair<const Predicate *, tf::Expr>> _indices;
      std::map<const Predicate *, std::vector<PropertyAccess>> _properties;
    };

    //*-- PatternEnumerator
    class PatternEnumerator: public Enumerator {
    public:
      PatternEnumerator(TermPattern pattern, const Predicate *predicate, const EnumerationTerms &terms,
                        AttributeManager &attribute_manager, tf::Context &context)
          : Enumerator(predicate, {}, attribute_manager, context), _pattern(std::move(pattern)),
            _indices(terms.indices()), _data(terms.data()) {}

      //*- properties

      bool has_terminated() const override { return _has_terminated; }

      //*- methods

      void enumerate() override {
        Substitutions assignment;
        _instantiate(_pattern.indices.size() + _pattern.data.size(), assignment);
        _has_terminated = true;
      }

    private:
      // Traverse the product in the original order, without materializing every assignment.
      void _instantiate(std::size_t count, Substitutions &assignment) {
        if(count == 0) {
          auto formula = context().substitute_free_constants(_pattern.formula, assignment);
          emit(formula);
          return;
        }
        auto i = count - 1;
        bool data = i >= _pattern.indices.size();
        const auto &variable = data ? _pattern.data[i - _pattern.indices.size()] : _pattern.indices[i];
        for(const auto &term: data ? _data : _indices) {
          assignment[variable] = term;
          _instantiate(i, assignment);
        }
      }

      TermPattern _pattern;
      Terms _indices, _data;
      bool _has_terminated = false;
    };

  } // namespace

  //*-- AttributeSynthesizer
  AttributeSynthesizer::AttributeSynthesizer(QuantifierManager &manager, const LearningViews &views) : _manager(views) {
    ProgramTermAnalyzer analyzer;
    _initial_value_bound = analyzer.analyze(manager.problem());
    auto &context = manager.context();
    for(const auto &[predicate, view]: views) {
      analyzer.add_properties(predicate, view, manager, _manager);
      EnumerationTerms terms(view, context, analyzer.indices(predicate, view));
      auto &enumerators = _enumerators[predicate];
      EnumerationTerms::Enumerators data;
      terms.create_enumerators(predicate, _manager, context, enumerators, data);
      for(const auto &pattern: analyzer.patterns) {
        if((!pattern.indices.empty() && terms.indices().empty()) || (!pattern.data.empty() && terms.data().empty())) {
          continue;
        }
        enumerators.push_back(std::make_unique<PatternEnumerator>(pattern, predicate, terms, _manager, context));
      }
      for(auto &enumerator: data) { enumerators.push_back(std::move(enumerator)); }
      for(const auto &enumerator: enumerators) {
        if(!enumerator->has_terminated()) { enumerator->enumerate(); }
      }
    }
  }

  bool AttributeSynthesizer::refine(const UnresolvedGroups &groups) {
    bool progress = false;
    for(const auto &[predicate, tied]: groups) {
      const auto &tests = attributes().at(predicate);
      auto start = tests.size();
      std::vector<tf::Expr> separators;
      for(const auto &enumerator: _enumerators.at(predicate)) {
        if(enumerator->has_terminated()) { continue; }
        for(const auto &group: tied) {
          if(auto test = enumerator->separator(group)) {
            separators.push_back(test);
            enumerator->enumerate();
            break;
          }
        }
      }

      // Prefer the next ordinary batch. If it leaves all signatures tied,
      // jump directly to a separating bound instead of counting up to it.
      auto useful = [&](const Attribute *test) {
        return std::any_of(tied.begin(), tied.end(), [&](const auto &group) { return test->separates(group); });
      };
      if(std::any_of(tests.begin() + start, tests.end(), useful)) {
        progress = true;
        continue;
      }
      for(const auto &test: separators) {
        auto previous = tests.size();
        auto attribute = _manager.get_attribute(predicate, test);
        if(tests.size() > previous && useful(attribute)) { progress = true; }
      }
    }
    return progress;
  }

} // namespace tapis::HornICE::qdt
