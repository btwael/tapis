//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/diagramization/aggregation.hh"

#include <algorithm>
#include <gmpxx.h>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include "termface/core/model.hh"
#include "tapis/aggregation/evaluator.hh"
#include "tapis/options.hh"

namespace tapis::diagramization {

  namespace tf = termface::core;

  namespace {

    using Terms = std::vector<tf::Expr>;
    using Kind = aggregation::Term::Kind;

    mpz_class integer(const tf::Value &value) {
      const auto &text = std::static_pointer_cast<tf::IntValue>(value)->value();
      if(text.starts_with("(- ") && text.ends_with(')')) { return -mpz_class(text.substr(3, text.size() - 4), 10); }
      return mpz_class(text, 10);
    }

    mpz_class integer(const tf::Expr &term, const ice::DatapointValues &values) {
      if(term->is_literal()) { return integer(std::static_pointer_cast<tf::Literal>(term)->value()); }
      return integer(ice::dimension_value(values, term));
    }

    void add_unique(Terms &targets, const tf::Expr &value) {
      if(std::none_of(targets.begin(), targets.end(), [&](const auto &literal) { return value->sy_equals(literal); })) {
        targets.push_back(value);
      }
    }

  } // namespace

  //*-- Aggregation::Candidates
  /// Index buckets include accumulators constrained by the length. Prefer
  /// the actual array subscripts and count targets in the first projection.
  class Aggregation::Candidates {
  public:
    explicit Candidates(const tapis::Problem &problem) {
      for(const auto &assertion: problem.assertions()) {
        _bindings.clear();
        _seen.clear();
        _recursive = false;
        _native = false;
        if(auto &clause = assertion.chc()) {
          for(const auto &atom: clause->body) { bind(problem, atom); }
          if(!clause->is_query()) {
            bind(problem, clause->head);
            auto head = &problem.predicate_of(clause->head);
            _recursive = std::any_of(clause->body.begin(), clause->body.end(),
                                     [&](const auto &atom) { return &problem.predicate_of(atom) == head; });
          }
        }
        _reads.clear();
        inspect(assertion.formula());
        if(_recursive && _native) { guard(assertion.chc()->guard); }
      }
      _bindings.clear();
      _seen.clear();
    }

    std::unordered_set<tf::Expr> bounds, targets;
    std::unordered_map<tf::Expr, Terms> offsets;
    Terms literals, interval_literals;
    bool ranges = false;

  private:
    std::unordered_map<tf::Expr, Terms> _bindings;
    std::unordered_set<tf::Expr> _seen, _reads;
    bool _recursive = false, _native = false;

    //*- methods

    void bind(const tapis::Problem &problem, const tf::Expr &atom) {
      const auto &parameters = problem.predicate_of(atom).parameters();
      const auto &arguments = arguments_of(atom);
      for(std::size_t i = 0; i < arguments.size(); ++i) {
        auto argument = arguments[i];
        if(argument->sort()->is_array()) { _native = true; }
        if(argument->is_constant() && argument->sort()->is_int()) { _bindings[argument].push_back(parameters[i]); }
      }
    }

    // A total array has no size term. The loop condition often supplies
    // both the end of the scan and the moving cut, e.g. i + 1 < n.
    void cut(const tf::Expr &expression, bool loop_guard = false) {
      if(expression->is_constant() && expression->sort()->is_int()) {
        bound(expression);
        return;
      }
      auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(expression);
      if(!app || app->arguments().size() != 2) { return; }
      auto &context = expression->context();
      auto op = app->$operator();
      if(op != context.Int.operators.add.get() && op != context.Int.operators.sub.get()) { return; }
      auto variable = app->arguments().front(), literal = app->arguments().back();
      if(variable->is_literal() && op == context.Int.operators.add.get()) { std::swap(variable, literal); }
      if(!literal->is_literal()) { return; }
      // When the loop reads at i, its prefix already ends at i on
      // entry. Prefer i+1 for a guard on i+1 when the read is shifted.
      if(loop_guard && _reads.contains(variable)) { return; }
      if(auto it = _bindings.find(variable); it != _bindings.end()) {
        for(const auto &parameter: it->second) {
          bounds.insert(parameter);
          add_unique(offsets[parameter], context.substitute_free_constants(expression, {{variable, parameter}}));
        }
      }
    }

    void bound(const tf::Expr &index) {
      // In particular, reading a[N-1] suggests the prefix ending at N.
      for(const auto &variable: index->context().free_variables(index)) {
        if(auto it = _bindings.find(variable); it != _bindings.end()) {
          bounds.insert(it->second.begin(), it->second.end());
        }
      }
    }

    void target(const tf::Expr &term) {
      if(!term->sort()->is_int()) { return; }
      auto value = term->context().simplify(term);
      if(value->is_literal()) { add_unique(literals, value); }
      if(auto it = _bindings.find(value); it != _bindings.end()) {
        targets.insert(it->second.begin(), it->second.end());
      }
    }

    void guard(const tf::Expr &expr) {
      auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(expr);
      if(!app) { return; }
      auto op = app->$operator();
      const auto &context = expr->context();
      if(op == context.Bool.operators.And.get()) {
        for(const auto &arg: app->arguments()) { guard(arg); }
      } else if(op == context.Int.operators.lt.get() || op == context.Int.operators.gt.get()) {
        for(const auto &arg: app->arguments()) { cut(arg, true); }
      }
    }

    void inspect(const tf::Expr &term) {
      if(!_seen.insert(term).second) { return; }
      if(auto quantified = std::dynamic_pointer_cast<tf::QuantifiedExpr>(term)) {
        inspect(quantified->formula());
        return;
      }
      auto app = std::dynamic_pointer_cast<tf::AppExpr>(term);
      if(!app) { return; }
      const auto &args = app->arguments();
      if(auto aggregate = aggregation::Term::match(term)) {
        bound(aggregate->upper());
        auto lower = term->context().simplify(aggregate->lower());
        bool prefix = false;
        if(aggregate->native()) {
          prefix = lower->sy_equals(term->context().Int.value("0")->expr());
          cut(lower);
          cut(aggregate->upper());
          for(auto endpoint: {lower, term->context().simplify(aggregate->upper())}) {
            if(endpoint->is_literal() && integer(std::static_pointer_cast<tf::Literal>(endpoint)->value()) != 0) {
              add_unique(interval_literals, endpoint);
            }
          }
        } else {
          prefix = lower->is_literal() && integer(std::static_pointer_cast<tf::Literal>(lower)->value()) <= 0;
        }
        if(!prefix) {
          ranges = true;
          bound(lower);
        }
        if(auto value = aggregate->counted_value()) { target(value); }
      } else if(auto operation = std::dynamic_pointer_cast<tf::OpAppExpr>(term); _recursive && operation) {
        // A one-off assignment between loops (for example a swap) need
        // not supply a moving bound or the value counted by either loop.
        const auto &name = operation->$operator()->name();
        if(name == "SizedArray.select" || name == "SizedArray.store" || name == "select" || name == "store") {
          if(_native) { _reads.insert(args[1]); }
          bound(args[1]);
        } else if(name == "=" && args.size() == 2) {
          for(std::size_t i = 0; i < 2; ++i) {
            auto read = std::dynamic_pointer_cast<tf::OpAppExpr>(args[i]);
            if(_native && read && read->$operator()->name() == "ite") {
              read = std::dynamic_pointer_cast<tf::OpAppExpr>(read->arguments()[1]);
            }
            if(read && (read->$operator()->name() == "select" || read->$operator()->name() == "SizedArray.select")) {
              target(args[1 - i]);
            }
          }
        }
      }
      for(const auto &arg: args) { inspect(arg); }
    }
  };

  //*-- Aggregation::Array
  /// Consecutive assignments of quantified indices share one concrete array.
  /// Prefix sums and sorted occurrence lists use linear space even when every
  /// element is a different target of count.
  class Aggregation::Array {
  public:
    Array(tf::Expr array, bool sum, bool count) : _array(std::move(array)), _sum(sum), _count(count) {}

    //*- methods

    void add_range(const tf::Expr &lower, const tf::Expr &upper, const Terms &targets, LearningView &view) {
      auto add = [&](tf::Expr term) {
        view.dimensions.push_back(term);
        view.buckets.emplace_back(data_bucket);
        _terms.push_back(std::move(term));
      };
      if(_sum) { add(aggregation::Term::make(_array, lower, upper)); }
      if(_count) {
        for(const auto &target: targets) { add(aggregation::Term::make(_array, lower, upper, target)); }
      }
    }

    void project(ice::DatapointValues &values) const {
      if(values.at(_array)->is_array()) { return project_native(values); }
      auto input = std::static_pointer_cast<tf::SizedArrayValue>(values.at(_array));
      if(input != _input) { prepare(std::move(input)); }
      auto &context = _array->context();
      auto clip = [&](const tf::Expr &term) {
        auto bound = integer(term, values);
        if(bound <= 0) { return std::size_t{0}; }
        return bound >= _input->size() ? _input->size() : static_cast<std::size_t>(bound.get_ui());
      };
      for(const auto &term: _terms) {
        auto aggregate = aggregation::Term::match(term);
        auto first = clip(aggregate->lower());
        auto end = clip(aggregate->upper());
        mpz_class result = 0;
        if(first < end) {
          if(auto target = aggregate->counted_value()) {
            auto found = _positions.find(integer(target, values));
            if(found != _positions.end()) {
              const auto &indices = found->second;
              auto begin = std::lower_bound(indices.begin(), indices.end(), first);
              result = std::lower_bound(begin, indices.end(), end) - begin;
            }
          } else {
            result = _prefix[end] - _prefix[first];
          }
        }
        values.emplace(term, context.Int.value(result.get_str()));
      }
    }

  private:
    tf::Expr _array;
    bool _sum, _count;
    Terms _terms;
    mutable std::shared_ptr<tf::SizedArrayValue> _input;
    mutable std::vector<mpz_class> _prefix;
    mutable std::map<mpz_class, std::vector<std::size_t>> _positions;

    //*- methods

    void project_native(ice::DatapointValues &values) const {
      aggregation::Evaluator evaluator(values.at(_array));
      auto value = [&](const tf::Expr &expr) {
        if(!expr) { return tf::Value{}; }
        if(auto literal = std::dynamic_pointer_cast<tf::Literal>(expr)) { return literal->value(); }
        if(!expr->is_constant()) {
          auto literal = std::dynamic_pointer_cast<tf::Literal>(expr->context().eval(expr, values));
          if(!literal) { throw tf::ModelEvaluationError("Incomplete native endpoint"); }
          return literal->value();
        }
        return ice::dimension_value(values, expr);
      };
      for(const auto &column: _terms) {
        auto term = *aggregation::Term::match(column);
        auto result = evaluator.value(value(term.lower()), value(term.upper()), value(term.counted_value()));
        values.emplace(column, std::move(result));
      }
    }

    void prepare(std::shared_ptr<tf::SizedArrayValue> input) const {
      _input = std::move(input);
      _positions.clear();
      if(_sum) { _prefix.resize(_input->size() + 1); }
      for(std::size_t i = 0; i < _input->size(); ++i) {
        auto value = integer(_input->elements()[i]);
        if(_sum) { _prefix[i + 1] = _prefix[i] + value; }
        if(_count) { _positions[value].push_back(i); }
      }
    }
  };

  //*-- Aggregation
  Aggregation::Aggregation(const tapis::Problem &problem, const aggregation::Plan &plan)
      : _plan(plan), _candidates(std::make_unique<Candidates>(problem)) {}

  Aggregation::~Aggregation() = default;

  void Aggregation::transform(Problem &problem) {
    _arrays.clear();
    _can_refine = false;
    for(auto &[predicate, view]: problem.views()) {
      auto source = view.source ? view.source : predicate;
      // Take a snapshot before adding dimensions. An index or cell chosen
      // from another array can bound a range or supply the counted value.
      auto &context = source->symbol()->context();
      auto zero = context.Int.value("0")->expr();
      Terms bounds, targets, other_bounds, other_targets;
      for(std::size_t i = 0; i < view.dimensions.size(); ++i) {
        const auto &dimension = view.dimensions[i];
        if(!dimension->sort()->is_int() || !dimension->is_constant()) { continue; }
        bool endpoint = std::ranges::any_of(view.endpoints, [&](const auto &entry) {
          return entry.first->sort()->is_array() && std::ranges::find(entry.second, dimension) != entry.second.end();
        });
        if(endpoint) { continue; }
        const auto &bucket = view.buckets[i];
        if(_candidates->bounds.contains(dimension) || bucket == index_quantifier_bucket) {
          bounds.push_back(dimension);
          if(!view.endpoints.empty() &&
             (bucket != index_quantifier_bucket || !get_options().ice.qdt.outer_aggregation)) {
            view.endpoint_indices.push_back(dimension);
          }
        } else if(is_index_candidate(bucket)) {
          other_bounds.push_back(dimension);
        }
        const auto &parameters = source->parameters();
        bool accessor =
                bucket == data_bucket && std::find(parameters.begin(), parameters.end(), dimension) == parameters.end();
        if(_candidates->targets.contains(dimension) || accessor) {
          targets.push_back(dimension);
        } else if(bucket != index_bucket && bucket != index_quantifier_bucket) {
          other_targets.push_back(dimension);
        }
      }
      if(_expanded || bounds.empty()) {
        bounds.insert(bounds.end(), other_bounds.begin(), other_bounds.end());
        other_bounds.clear();
      }
      auto literals = _candidates->literals;
      auto requested = literals.size();
      add_unique(literals, zero);
      add_unique(literals, context.Int.value("1")->expr());
      bool all_targets = _expanded || (targets.empty() && !requested);
      if(all_targets) { targets.insert(targets.end(), other_targets.begin(), other_targets.end()); }
      targets.insert(targets.end(), literals.begin(), all_targets ? literals.end() : literals.begin() + requested);
      for(std::size_t i = 0; i < source->parameters().size(); ++i) {
        auto array = source->parameters()[i];
        auto sort = std::dynamic_pointer_cast<tf::SizedArraySort>(array->sort());
        auto native = std::dynamic_pointer_cast<tf::ArraySort>(array->sort());
        if(!((sort && sort->element()->is_int()) || (native && native->element()->is_int()))) { continue; }
        const auto &info = source->parameter_info(i);
        if(info.is_shadow && get_options().ice.qdt.abstract_summary_input_arrays) { continue; }
        bool sum = _plan.selects(Kind::sum, info.name);
        bool count = _plan.selects(Kind::count, info.name);
        if(!sum && !count) { continue; }

        auto &columns = _arrays[predicate].emplace_back(array, sum, count);
        if(native) {
          // A total array has no distinguished right boundary. Try ranges
          // from the program, then let discovery introduce symbolic cuts.
          Terms cuts;
          for(const auto &bound: bounds) {
            if(auto it = _candidates->offsets.find(bound); it != _candidates->offsets.end()) {
              cuts.insert(cuts.end(), it->second.begin(), it->second.end());
            }
          }
          cuts.insert(cuts.end(), bounds.begin(), bounds.end());
          cuts.insert(cuts.end(), _candidates->interval_literals.begin(), _candidates->interval_literals.end());
          if(auto endpoints = view.endpoints.find(array); endpoints != view.endpoints.end()) {
            cuts.insert(cuts.end(), endpoints->second.begin(), endpoints->second.end());
          }
          for(const auto &upper: cuts) { columns.add_range(zero, upper, targets, view); }
          if(_expanded || _candidates->ranges) {
            for(const auto &lower: cuts) {
              columns.add_range(lower, zero, targets, view);
              for(const auto &upper: cuts) {
                if(lower != upper) { columns.add_range(lower, upper, targets, view); }
              }
            }
          }
          if(!cuts.empty() || !other_bounds.empty()) { _can_refine = true; }
          continue;
        }
        auto length = source->length(i);
        if(auto it = view.endpoints.find(array); it != view.endpoints.end()) {
          // Keep the total available while moving a cut. In a second scan
          // the result of the first scan often remains a live scalar.
          for(const auto &q: it->second) { columns.add_range(zero, q, targets, view); }
          columns.add_range(zero, length, targets, view);
          for(const auto &q: it->second) {
            columns.add_range(q, length, targets, view);
            for(const auto &r: it->second) {
              if(q != r) { columns.add_range(q, r, targets, view); }
            }
          }
          if(count && !all_targets && (!other_targets.empty() || literals.size() > requested)) { _can_refine = true; }
          continue;
        }
        for(const auto &upper: bounds) { columns.add_range(zero, upper, targets, view); }
        columns.add_range(zero, length, targets, view);
        bool suffixes = _expanded || sum || _candidates->ranges || source->kind() == PredicateKind::summary;
        if(suffixes) {
          for(const auto &lower: bounds) { columns.add_range(lower, length, targets, view); }
        }

        // Recursive summaries can cover an arbitrary slice of the input.
        // Otherwise try prefixes and suffixes first, then refine on demand.
        if(_expanded || _candidates->ranges || source->kind() == PredicateKind::summary) {
          for(const auto &lower: bounds) {
            for(const auto &upper: bounds) {
              if(lower != upper) { columns.add_range(lower, upper, targets, view); }
            }
          }
        } else if(bounds.size() > 1) {
          _can_refine = true;
        }
        if(!other_bounds.empty() ||
           (count && !all_targets && (!other_targets.empty() || literals.size() > requested)) ||
           (!suffixes && !bounds.empty())) {
          _can_refine = true;
        }
      }
    }
  }

  z3::expr Aggregation::project(const ice::Datapoint *, const Predicate *predicate, const ice::DatapointValues &values,
                                const Next &next) const try {
    auto found = _arrays.find(predicate);
    if(found == _arrays.end()) { return next(predicate, values); }
    auto projected = values;
    for(const auto &array: found->second) { array.project(projected); }
    return next(predicate, projected);
  } catch(const tf::ModelEvaluationError &error) { throw ice::SolverUnknown(error.what()); }

  bool Aggregation::refine(const ice::DatapointSet &) {
    if(!_can_refine || _expanded) { return false; }
    _expanded = true;
    return true;
  }

} // namespace tapis::diagramization
