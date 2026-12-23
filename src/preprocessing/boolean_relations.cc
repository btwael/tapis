//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/preprocessing/boolean_relations.hh"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <unordered_map>
#include "signatures.hh"
#include "tapis/options.hh"
#include "termface/z3.hh"

namespace tapis::preprocessing {

  namespace tf = termface::core;

  namespace {

    using signatures::free_variables;
    using signatures::Variables;
    using tf::Expr;
    using Clock = std::chrono::steady_clock;

    void conjuncts(const Expr &formula, std::vector<Expr> &result) {
      auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(formula);
      if(app && app->$operator() == formula->context().Bool.operators.And.get()) {
        for(const auto &argument: app->arguments()) { conjuncts(argument, result); }
      } else {
        result.push_back(formula);
      }
    }

    // Local total definitions may be forgotten when they cannot affect any
    // predicate argument or remaining guard constraint. Cycles and duplicate
    // definitions stay as constraints: totality must not be assumed for them.
    void slice_definitions(CHCClause &clause) {
      std::vector<Expr> parts;
      conjuncts(clause.guard, parts);
      Variables locals(clause.variables.begin(), clause.variables.end()), needed;
      std::unordered_map<Expr, std::vector<std::size_t>> definitions;
      std::vector<Expr> outputs(parts.size());
      std::vector<Variables> dependencies;
      dependencies.reserve(parts.size());
      for(std::size_t i = 0; i < parts.size(); ++i) {
        dependencies.push_back(free_variables(parts[i]));
        auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(parts[i]);
        if(app == nullptr || app->$operator() != clause.guard->context().Bool.operators.eq.get() ||
           app->arguments().size() != 2) {
          continue;
        }
        auto output = app->arguments()[0];
        if(!output->sort()->is_bool() || !locals.contains(output) || !output->is_constant()) { continue; }
        auto inputs = free_variables(app->arguments()[1]);
        if(inputs.contains(output)) { continue; }
        outputs[i] = output;
        auto &indices = definitions[output];
        if(!indices.empty()) needed.insert(output);
        indices.push_back(i);
      }
      std::unordered_map<Expr, unsigned> color;
      std::function<void(const Expr &)> visit = [&](const Expr &output) {
        if(color[output] == 2) { return; }
        if(color[output] == 1) {
          needed.insert(output);
          return;
        }
        color[output] = 1;
        for(const auto &input: dependencies[definitions.at(output).front()]) {
          if(input != output && definitions.contains(input)) { visit(input); }
        }
        color[output] = 2;
      };
      for(const auto &[output, _]: definitions) { visit(output); }
      for(const auto &atom: clause.body) {
        auto used = free_variables(atom);
        needed.insert(used.begin(), used.end());
      }
      auto used = free_variables(clause.head);
      needed.insert(used.begin(), used.end());
      for(std::size_t i = 0; i < parts.size(); ++i) {
        if(outputs[i] == nullptr) { needed.insert(dependencies[i].begin(), dependencies[i].end()); }
      }
      std::vector<Expr> pending(needed.begin(), needed.end());
      while(!pending.empty()) {
        auto output = pending.back();
        pending.pop_back();
        auto found = definitions.find(output);
        if(found == definitions.end()) continue;
        for(auto i: found->second) {
          for(const auto &input: dependencies[i]) {
            if(needed.insert(input).second) { pending.push_back(input); }
          }
        }
      }
      std::vector<Expr> kept;
      for(std::size_t i = 0; i < parts.size(); ++i) {
        if(outputs[i] == nullptr || needed.contains(outputs[i])) { kept.push_back(parts[i]); }
      }
      clause.guard = kept.empty() ? clause.guard->context().Bool.True() : clause.guard->context().And(std::move(kept));
    }

    // Tseitin CNF with an explicit protected interface. Only private Boolean
    // variables can be projected out. Non-Boolean constraints are opaque atoms;
    // variables occurring inside them are never eliminated or identified.
    //*-- Relation
    class Relation {
    public:
      explicit Relation(const CHCClause &clause)
          : _context(clause.guard->context()), _locals(clause.variables.begin(), clause.variables.end()) {
        _node(_context.Bool.True());
        for(const auto &variable: clause.variables) {
          if(variable->sort()->is_bool()) { _atom(variable); }
        }
        std::vector<Expr> parts;
        conjuncts(clause.guard, parts);
        for(const auto &part: parts) {
          auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(part);
          if(app && app->$operator() == _context.Bool.operators.eq.get() && app->arguments().size() == 2 &&
             app->arguments()[0]->is_constant() && app->arguments()[0]->sort()->is_bool()) {
            auto output = _atom(app->arguments()[0]);
            auto input = _encode(app->arguments()[1]);
            _add({-output, input});
            _add({output, -input});
            if(!_nodes[output].alias) { _nodes[output].alias = input; }
          } else {
            _add({_encode(part)});
          }
        }
        auto protect = [&](const Expr &atom) {
          for(const auto &variable: free_variables(atom)) {
            if(variable->sort()->is_bool() && _locals.contains(variable)) { _nodes[_atom(variable)].frozen = true; }
          }
        };
        for(const auto &atom: clause.body) { protect(atom); }
        protect(clause.head);
        // Explicit Boolean equalities already prove their aliases. Avoid
        // rediscovering every Tseitin alias with a separate SAT query.
        for(std::size_t id = 2; id < _nodes.size(); ++id) {
          if(_nodes[id].alias) { _identify(int(id), _nodes[id].alias); }
        }
        _rebuild();
      }

      //*- methods

      void simplify(CHCClause &clause, Clock::time_point deadline) {
        // Cheap exact cleanup first, then spend the remaining budget on semantic
        // equivalences of the smaller relation.
        _cleanup(deadline);
        try {
          _functional_reduce(deadline);
        } catch(const std::runtime_error &) {
          // Unsupported theories or solver failures cannot justify a merge.
        } catch(const std::logic_error &) {}
        _rebuild();
        _cleanup(deadline);
        std::unordered_map<Expr, Expr> substitutions;
        for(const auto &variable: clause.variables) {
          if(auto found = _encoded.find(variable); found != _encoded.end()) {
            auto replacement = _representative(found->second);
            if(replacement != found->second) { substitutions.emplace(variable, _expression(replacement)); }
          }
        }
        clause.guard = _context.substitute_free_constants(_formula(), substitutions);
        for(auto &atom: clause.body) { atom = _context.substitute_free_constants(atom, substitutions); }
        clause.head = _context.substitute_free_constants(clause.head, std::move(substitutions));
        Variables used = free_variables(clause.guard);
        for(const auto &atom: clause.body) {
          auto found = free_variables(atom);
          used.insert(found.begin(), found.end());
        }
        auto head = free_variables(clause.head);
        used.insert(head.begin(), head.end());
        std::erase_if(clause.variables, [&](const auto &variable) { return !used.contains(variable); });
        Variables retained(clause.variables.begin(), clause.variables.end());
        for(std::size_t id = 2; id < _nodes.size(); ++id) {
          auto expr = _nodes[id].expression;
          if(expr && !_locals.contains(expr) && expr->is_constant() && used.contains(expr) &&
             retained.insert(expr).second) {
            // Only fresh Tseitin symbols belong here; background constants stay free.
            if(_nodes[id].gate) { clause.variables.push_back(expr); }
          }
        }
      }

    private:
      struct Node {
        Expr expression;
        std::vector<int> inputs; // AND gate; its output is this node's positive literal.
        int alias = 0;
        bool gate = false, frozen = false, theory = false;
      };

      struct Clause {
        std::vector<int> literals;
        bool active = true;
      };

      tf::Context &_context;
      Variables _locals;
      std::vector<Node> _nodes{{}};
      std::unordered_map<Expr, int> _encoded;
      std::map<std::vector<int>, int> _gates;
      std::vector<Clause> _clauses;
      std::vector<int> _parents{0};
      std::vector<std::vector<std::size_t>> _occurrences;
      bool _contradiction = false;

      //*- methods

      void _cleanup(Clock::time_point deadline) {
        _propagate();
        _rebuild();
        _eliminate(deadline);
        _propagate();
        _rebuild();
        _subsume(deadline);
        _propagate();
        _rebuild();
      }

      int _node(Expr expression = {}) {
        auto id = static_cast<int>(_nodes.size());
        _nodes.push_back({std::move(expression), {}});
        _parents.push_back(id);
        return id;
      }

      int _atom(const Expr &expr) {
        if(auto found = _encoded.find(expr); found != _encoded.end()) { return found->second; }
        auto id = _node(expr);
        _encoded.emplace(expr, id);
        _nodes[id].frozen = !expr->is_constant() || !_locals.contains(expr);
        _nodes[id].theory = _nodes[id].frozen;
        if(!expr->is_constant()) {
          for(const auto &variable: free_variables(expr)) {
            if(variable->sort()->is_bool()) {
              auto dependency = _atom(variable);
              _nodes[dependency].frozen = _nodes[dependency].theory = true;
            }
          }
        }
        return id;
      }

      static bool _normalize(std::vector<int> &literals) {
        std::sort(literals.begin(), literals.end());
        literals.erase(std::unique(literals.begin(), literals.end()), literals.end());
        for(auto literal: literals) {
          if(literal == 1 || std::binary_search(literals.begin(), literals.end(), -literal)) { return false; }
        }
        std::erase(literals, -1);
        return true;
      }

      void _add(std::vector<int> literals) {
        if(!_normalize(literals)) { return; }
        if(literals.empty()) { _contradiction = true; }
        auto index = _clauses.size();
        _clauses.push_back({std::move(literals)});
        if(!_occurrences.empty()) {
          for(auto literal: _clauses.back().literals) { _occurrences[std::abs(literal)].push_back(index); }
        }
      }

      int _conjunction(std::vector<int> arguments) {
        if(std::ranges::find(arguments, -1) != arguments.end()) { return -1; }
        std::erase(arguments, 1);
        std::sort(arguments.begin(), arguments.end());
        arguments.erase(std::unique(arguments.begin(), arguments.end()), arguments.end());
        for(auto argument: arguments) {
          if(std::binary_search(arguments.begin(), arguments.end(), -argument)) { return -1; }
        }
        if(arguments.empty()) { return 1; }
        if(arguments.size() == 1) { return arguments[0]; }
        if(auto found = _gates.find(arguments); found != _gates.end()) { return found->second; }
        auto id = _node();
        _nodes[id].gate = true;
        _nodes[id].inputs = arguments;
        _gates.emplace(arguments, id);
        for(auto argument: arguments) { _add({-id, argument}); }
        std::vector<int> reverse{id};
        for(auto argument: arguments) { reverse.push_back(-argument); }
        _add(std::move(reverse));
        return id;
      }

      int _disjunction(std::vector<int> arguments) {
        for(auto &argument: arguments) { argument = -argument; }
        return -_conjunction(std::move(arguments));
      }

      int _xor(int a, int b) { return _disjunction({_conjunction({a, -b}), _conjunction({-a, b})}); }

      int _encode(const Expr &expr) {
        if(auto found = _encoded.find(expr); found != _encoded.end()) { return found->second; }
        if(expr->sy_equals(_context.Bool.True())) { return 1; }
        if(expr->sy_equals(_context.Bool.False())) { return -1; }
        auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(expr);
        if(app == nullptr) { return _atom(expr); }
        const auto &name = app->$operator()->name();
        const auto &args = app->arguments();
        bool supported = name == "not" || name == "and" || name == "or" || name == "=>" || name == "xor" ||
                         name == "ite" ||
                         ((name == "=" || name == "distinct") && !args.empty() && args[0]->sort()->is_bool());
        if(!supported) { return _atom(expr); }
        std::vector<int> inputs;
        for(const auto &argument: args) { inputs.push_back(_encode(argument)); }
        int result;
        if(name == "not") {
          result = -inputs[0];
        } else if(name == "and") {
          result = _conjunction(std::move(inputs));
        } else if(name == "or") {
          result = _disjunction(std::move(inputs));
        } else if(name == "=>") {
          result = _disjunction({-inputs[0], inputs[1]});
        } else if(name == "ite") {
          result = _disjunction({_conjunction({inputs[0], inputs[1]}), _conjunction({-inputs[0], inputs[2]})});
        } else if(name == "xor") {
          result = -1;
          for(auto input: inputs) { result = _xor(result, input); }
        } else {
          std::vector<int> equalities;
          for(std::size_t i = 1; i < inputs.size(); ++i) {
            if(name == "=") {
              equalities.push_back(-_xor(inputs[0], inputs[i]));
            } else {
              for(std::size_t j = 0; j < i; ++j) { equalities.push_back(_xor(inputs[j], inputs[i])); }
            }
          }
          result = _conjunction(std::move(equalities));
        }
        _encoded.emplace(expr, result);
        return result;
      }

      int _representative(int literal) {
        auto id = std::abs(literal);
        if(_parents[id] != id) { _parents[id] = _representative(_parents[id]); }
        return literal < 0 ? -_parents[id] : _parents[id];
      }

      void _identify(int left, int right) {
        left = _representative(left);
        right = _representative(right);
        if(left == right) { return; }
        if(left == -right) {
          _contradiction = true;
          return;
        }
        if(_nodes[std::abs(left)].theory || _nodes[std::abs(right)].theory) { return; }
        if(std::abs(left) < std::abs(right)) { std::swap(left, right); }
        auto id = std::abs(left);
        _parents[id] = left < 0 ? -right : right;
        _nodes[std::abs(right)].frozen |= _nodes[id].frozen;
      }

      Expr _expression(int literal) {
        auto id = std::abs(literal);
        if(_nodes[id].expression == nullptr) {
          _nodes[id].expression = _context.fresh_constant("!bool.aux", _context.Bool.sort());
        }
        return literal < 0 ? _context.Not(_nodes[id].expression) : _nodes[id].expression;
      }

      void _rebuild() {
        auto old = std::move(_clauses);
        _clauses.clear();
        _occurrences.assign(_nodes.size(), {});
        for(auto &clause: old) {
          if(!clause.active) { continue; }
          for(auto &literal: clause.literals) { literal = _representative(literal); }
          _add(std::move(clause.literals));
        }
      }

      void _propagate() {
        std::deque<int> units;
        for(const auto &clause: _clauses) {
          if(clause.active && clause.literals.size() == 1) { units.push_back(clause.literals[0]); }
        }
        std::vector<int> values(_nodes.size());
        values[1] = 1;
        while(!units.empty() && !_contradiction) {
          auto unit = units.front();
          units.pop_front();
          auto id = std::abs(unit), value = unit > 0 ? 1 : -1;
          if(values[id] != 0) {
            if(values[id] != value) { _contradiction = true; }
            continue;
          }
          values[id] = value;
          // Unit assignments are exact under this guard, including on interface
          // coordinates; rewrite their predicate occurrences together with it.
          if(!_nodes[id].theory) { _parents[id] = value; }
          for(auto index: _occurrences[id]) {
            auto &clause = _clauses[index];
            if(!clause.active) { continue; }
            if(std::ranges::find(clause.literals, unit) != clause.literals.end()) {
              clause.active = false;
              continue;
            }
            auto before = clause.literals.size();
            std::erase(clause.literals, -unit);
            if(clause.literals.size() == before) { continue; }
            if(clause.literals.empty()) {
              _contradiction = true;
              break;
            }
            if(clause.literals.size() == 1) { units.push_back(clause.literals[0]); }
          }
        }
        // A theory-dependent coordinate cannot be substituted away. Its unit
        // must remain explicit, or another atom could lose its correlation.
        for(std::size_t id = 2; id < _nodes.size(); ++id) {
          if(values[id] && _nodes[id].theory) { _add({values[id] > 0 ? int(id) : -int(id)}); }
        }
      }

      void _eliminate(Clock::time_point deadline) {
        for(std::size_t id = 2; id < _nodes.size() && !_contradiction; ++id) {
          if(Clock::now() >= deadline) { break; }
          if(_nodes[id].frozen || _parents[id] != int(id)) { continue; }
          std::vector<std::size_t> positive, negative;
          for(auto index: _occurrences[id]) {
            const auto &clause = _clauses[index];
            if(!clause.active) { continue; }
            if(std::ranges::find(clause.literals, int(id)) != clause.literals.end()) {
              positive.push_back(index);
            } else if(std::ranges::find(clause.literals, -int(id)) != clause.literals.end()) {
              negative.push_back(index);
            }
          }
          auto cost = positive.size() + negative.size();
          if(cost == 0 || cost > 64) { continue; }
          std::vector<std::vector<int>> resolvents;
          bool affordable = true;
          for(auto p: positive) {
            for(auto n: negative) {
              auto literals = _clauses[p].literals;
              literals.insert(literals.end(), _clauses[n].literals.begin(), _clauses[n].literals.end());
              std::erase(literals, int(id));
              std::erase(literals, -int(id));
              if(_normalize(literals)) { resolvents.push_back(std::move(literals)); }
              if(resolvents.size() > cost) {
                affordable = false;
                break;
              }
            }
            if(!affordable) { break; }
          }
          if(!affordable) { continue; }
          for(auto index: positive) { _clauses[index].active = false; }
          for(auto index: negative) { _clauses[index].active = false; }
          for(auto &literals: resolvents) { _add(std::move(literals)); }
        }
      }

      void _subsume(Clock::time_point deadline) {
        std::vector<std::size_t> order;
        for(std::size_t i = 0; i < _clauses.size(); ++i) {
          if(_clauses[i].active) { order.push_back(i); }
        }
        std::sort(order.begin(), order.end(),
                  [&](auto a, auto b) { return _clauses[a].literals.size() < _clauses[b].literals.size(); });
        for(auto i: order) {
          if(Clock::now() >= deadline) { break; }
          const auto &small = _clauses[i];
          if(!small.active || small.literals.empty()) { continue; }
          auto pivot = *std::min_element(small.literals.begin(), small.literals.end(), [&](auto a, auto b) {
            return _occurrences[std::abs(a)].size() < _occurrences[std::abs(b)].size();
          });
          for(auto j: _occurrences[std::abs(pivot)]) {
            auto &large = _clauses[j];
            if(i == j || !large.active || small.literals.size() > large.literals.size()) { continue; }
            if(std::includes(large.literals.begin(), large.literals.end(), small.literals.begin(),
                             small.literals.end())) {
              large.active = false;
              continue;
            }
            // Self-subsuming resolution: (A or x) and (A or B or !x)
            // permits deleting !x from the second clause without projection.
            int missing = 0;
            for(auto literal: small.literals) {
              if(std::binary_search(large.literals.begin(), large.literals.end(), literal)) { continue; }
              if(missing != 0) {
                missing = 0;
                break;
              }
              missing = literal;
            }
            if(missing != 0 && std::binary_search(large.literals.begin(), large.literals.end(), -missing)) {
              std::erase(large.literals, -missing);
              if(large.literals.empty()) { _contradiction = true; }
            }
          }
        }
      }

      void _functional_reduce(Clock::time_point deadline) {
        using Bits = std::array<std::uint64_t, 2>;
        std::vector<Bits> signatures(_nodes.size());
        std::vector<unsigned> state(_nodes.size());
        std::uint64_t random = 0x9e3779b97f4a7c15ULL;
        auto next = [&]() {
          random ^= random << 13;
          random ^= random >> 7;
          random ^= random << 17;
          return random;
        };
        std::function<bool(int)> simulate = [&](int id) {
          if(state[id] == 2) { return true; }
          if(state[id] != 0) { return false; }
          state[id] = 1;
          Bits bits{~std::uint64_t(0), ~std::uint64_t(0)};
          auto inputs = _nodes[id].inputs;
          if(_nodes[id].alias) { inputs = {_nodes[id].alias}; }
          if(id != 1 && inputs.empty()) { bits = {next(), next()}; }
          for(auto input: inputs) {
            if(!simulate(std::abs(input))) {
              state[id] = 3;
              return false;
            }
            for(unsigned k = 0; k < 2; ++k) {
              bits[k] &= input < 0 ? ~signatures[std::abs(input)][k] : signatures[input][k];
            }
          }
          signatures[id] = bits;
          state[id] = 2;
          return true;
        };
        std::map<Bits, int> groups;
        std::unique_ptr<termface::Z3Solver> solver;
        std::vector<bool> active(_nodes.size());
        active[1] = true;
        for(const auto &clause: _clauses) {
          if(clause.active) {
            for(auto literal: clause.literals) { active[std::abs(literal)] = true; }
          }
        }
        for(std::size_t id = 1; id < _nodes.size(); ++id) {
          if(Clock::now() >= deadline) { break; }
          if(!active[id] || _representative(int(id)) != int(id)) { continue; }
          if(!simulate(int(id))) { continue; }
          auto bits = signatures[id];
          int signed_id = int(id);
          if(bits[0] >> 63) {
            for(auto &word: bits) { word = ~word; }
            signed_id = -signed_id;
          }
          auto [entry, inserted] = groups.emplace(bits, signed_id);
          if(inserted || _nodes[id].theory || (!_nodes[id].gate && !_nodes[id].alias)) { continue; }
          if(!solver) {
            solver = std::make_unique<termface::Z3Solver>(_context);
            solver->add(_formula());
          }
          const auto &options = get_options().preprocessing;
          auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
          if(remaining <= 0) { break; }
          auto timeout = options.boolean_relations_timeout_ms;
          if(deadline != Clock::time_point::max()) {
            timeout = timeout == 0 ? unsigned(remaining) : std::min(timeout, unsigned(remaining));
          }
          solver->set_timeout(timeout);
          auto result = solver->check({_context.Xor(_expression(signed_id), _expression(entry->second))});
          if(result != tf::CheckResult::unsat) { continue; }
          auto replacement = _representative(signed_id > 0 ? entry->second : -entry->second);
          _parents[id] = replacement;
          _nodes[std::abs(replacement)].frozen |= _nodes[id].frozen;
        }
      }

      Expr _formula() {
        if(_contradiction) { return _context.Bool.False(); }
        std::vector<Expr> conditions;
        for(const auto &clause: _clauses) {
          if(!clause.active) { continue; }
          std::vector<Expr> literals;
          for(auto literal: clause.literals) { literals.push_back(_expression(literal)); }
          conditions.push_back(_context.Or(std::move(literals)));
        }
        return conditions.empty() ? _context.Bool.True() : _context.And(std::move(conditions));
      }
    };

  } // namespace

  //*-- BooleanRelations
  Problem BooleanRelations::transform(const Problem &problem) {
    auto budget = get_options().preprocessing.boolean_relations_budget_ms;
    auto deadline = budget == 0 ? Clock::time_point::max() : Clock::now() + std::chrono::milliseconds(budget);
    Problem::ArgumentSignedness signedness;
    auto transfer = [&](const tf::Expr &source, const tf::Expr &target) {
      auto entry = problem.argument_signedness().find(source);
      if(entry != problem.argument_signedness().end()) { signedness.emplace(target, entry->second); }
    };
    std::vector<Assertion> assertions;
    for(const auto &assertion: problem.assertions()) {
      if(!assertion.chc()) throw std::invalid_argument("Boolean relations require Horn clauses");
      const auto &original = *assertion.chc();
      // Leave theory-only clauses intact and stop allocating gates once the
      // optional simplification budget is exhausted.
      if(Clock::now() >= deadline ||
         std::ranges::none_of(original.variables, [](const auto &variable) { return variable->sort()->is_bool(); })) {
        for(const auto &atom: original.body) transfer(atom, atom);
        if(!original.is_query()) transfer(original.head, original.head);
        assertions.push_back(assertion);
        continue;
      }

      auto clause = original;
      slice_definitions(clause);
      Relation relation(clause);
      relation.simplify(clause, deadline);
      for(std::size_t i = 0; i < clause.body.size(); ++i) transfer(original.body[i], clause.body[i]);
      if(!clause.is_query()) transfer(original.head, clause.head);
      assertions.emplace_back(std::move(clause));
    }

    Problem result(problem.context(), problem.predicates(), std::move(assertions), std::move(signedness));
    if(problem.preanalysis()) result.set_preanalysis(*problem.preanalysis());
    return result;
  }

} // namespace tapis::preprocessing
