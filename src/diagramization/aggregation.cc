//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/diagramization/aggregation.hh"

#include <algorithm>
#include <gmpxx.h>
#include <unordered_map>
#include <unordered_set>
#include <utility>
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

    void add_literal(Terms &targets, const tf::Expr &value) {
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
        if(auto &clause = assertion.chc()) {
          for(const auto &atom: clause->body) { bind(problem, atom); }
          if(!clause->is_query()) {
            bind(problem, clause->head);
            auto head = &problem.predicate_of(clause->head);
            _recursive = std::any_of(clause->body.begin(), clause->body.end(),
                                     [&](const auto &atom) { return &problem.predicate_of(atom) == head; });
          }
        }
        inspect(assertion.formula());
      }
      _bindings.clear();
      _seen.clear();
    }

    std::unordered_set<tf::Expr> bounds, targets;
    Terms literals;
    bool ranges = false;

  private:
    std::unordered_map<tf::Expr, Terms> _bindings;
    std::unordered_set<tf::Expr> _seen;
    bool _recursive = false;

    //*- methods

    void bind(const tapis::Problem &problem, const tf::Expr &atom) {
      const auto &parameters = problem.predicate_of(atom).parameters();
      const auto &arguments = arguments_of(atom);
      for(std::size_t i = 0; i < arguments.size(); ++i) {
        auto argument = arguments[i];
        if(argument->is_constant() && argument->sort()->is_int()) { _bindings[argument].push_back(parameters[i]); }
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
      if(value->is_literal()) { add_literal(literals, value); }
      if(auto it = _bindings.find(value); it != _bindings.end()) {
        targets.insert(it->second.begin(), it->second.end());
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
        if(!lower->is_literal() || integer(std::static_pointer_cast<tf::Literal>(lower)->value()) > 0) {
          ranges = true;
          bound(lower);
        }
        if(auto value = aggregate->counted_value()) { target(value); }
      } else if(auto operation = std::dynamic_pointer_cast<tf::OpAppExpr>(term); _recursive && operation) {
        // A one-off assignment between loops (for example a swap) need
        // not supply a moving bound or the value counted by either loop.
        const auto &name = operation->$operator()->name();
        if(name == "SizedArray.select" || name == "SizedArray.store") {
          bound(args[1]);
        } else if(name == "=" && args.size() == 2) {
          for(std::size_t i = 0; i < 2; ++i) {
            auto read = std::dynamic_pointer_cast<tf::OpAppExpr>(args[i]);
            if(read && read->$operator() == term->context().SizedArray.operators.select.get()) { target(args[1 - i]); }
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
      auto &arrays = _array->context().SizedArray;
      auto add = [&](tf::Expr term) {
        view.dimensions.push_back(term);
        view.buckets.emplace_back(data_bucket);
        _terms.push_back(std::move(term));
      };
      if(_sum) { add(arrays.sum(_array, lower, upper)); }
      if(_count) {
        for(const auto &target: targets) { add(arrays.count(_array, lower, upper, target)); }
      }
    }

    void project(ice::DatapointValues &values) const {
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
      add_literal(literals, zero);
      add_literal(literals, context.Int.value("1")->expr());
      bool all_targets = _expanded || (targets.empty() && !requested);
      if(all_targets) { targets.insert(targets.end(), other_targets.begin(), other_targets.end()); }
      targets.insert(targets.end(), literals.begin(), all_targets ? literals.end() : literals.begin() + requested);
      for(std::size_t i = 0; i < source->parameters().size(); ++i) {
        auto array = source->parameters()[i];
        auto sort = std::dynamic_pointer_cast<tf::SizedArraySort>(array->sort());
        if(!sort || !sort->element()->is_int()) { continue; }
        const auto &info = source->parameter_info(i);
        if(info.is_shadow && get_options().ice.qdt.abstract_summary_input_arrays) { continue; }
        bool sum = _plan.selects(Kind::sum, info.name);
        bool count = _plan.selects(Kind::count, info.name);
        if(!sum && !count) { continue; }

        auto &columns = _arrays[predicate].emplace_back(array, sum, count);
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
                                const Next &next) const {
    auto found = _arrays.find(predicate);
    if(found == _arrays.end()) { return next(predicate, values); }
    auto projected = values;
    for(const auto &array: found->second) { array.project(projected); }
    return next(predicate, projected);
  }

  bool Aggregation::refine(const ice::DatapointSet &) {
    if(!_can_refine || _expanded) { return false; }
    _expanded = true;
    return true;
  }

} // namespace tapis::diagramization
