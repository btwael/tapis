//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/aggregation/evaluator.hh"

#include <algorithm>
#include <gmpxx.h>
#include <map>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include "termface/core/context.hh"
#include "termface/core/model.hh"

namespace tapis::aggregation {

  namespace tf = termface::core;

  namespace {

    mpz_class integer(const tf::Value &value) {
      if(!value || !value->is_int()) { throw std::invalid_argument("Expected an integer aggregate argument"); }
      const auto &text = std::static_pointer_cast<tf::IntValue>(value)->value();
      if(text.starts_with("(- ") && text.ends_with(')')) { return -mpz_class(text.substr(3, text.size() - 4), 10); }
      return mpz_class(text, 10);
    }

    tf::Value literal(const tf::Expr &term) {
      auto result = std::dynamic_pointer_cast<tf::Literal>(term);
      return result ? result->value() : nullptr;
    }

    //*-- Partition
    /// A comparison against an integer changes truth at one or two cuts.
    /// If every occurrence of the index has this form, the whole read is
    /// constant between successive cuts, including both infinite tails.
    class Partition {
    public:
      explicit Partition(tf::Expr index) : _index(std::move(index)) {}

      std::map<mpz_class, std::vector<tf::Expr>> cuts;

      //*- methods

      bool collect(const tf::Expr &term) {
        if(term->is_literal() || _tests.contains(term)) { return true; }
        auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(term);
        if(!app) { return false; }
        const auto &args = app->arguments();
        if(args.size() == 2 && (args[0] == _index || args[1] == _index)) {
          bool left = args[0] == _index;
          auto other = literal(args[left ? 1 : 0]);
          if(!other || !other->is_int()) { return false; }
          auto point = integer(other);
          auto &context = term->context();
          const auto &boolean = context.Bool.operators;
          const auto &number = context.Int.operators;
          auto op = app->$operator();
          if(op == boolean.eq.get() || op == boolean.distinct.get()) {
            _tests[term] = context.Bool.value(op == boolean.distinct.get());
            cuts[point].push_back(term);
            cuts[point + 1].push_back(term);
          } else {
            bool less = op == (left ? number.lt : number.gt).get();
            bool greater = op == (left ? number.gt : number.lt).get();
            bool at_most = op == (left ? number.le : number.ge).get();
            bool at_least = op == (left ? number.ge : number.le).get();
            if(!less && !greater && !at_most && !at_least) { return false; }
            _tests[term] = context.Bool.value(less || at_most);
            cuts[point + (greater || at_most ? 1 : 0)].push_back(term);
          }
          return true;
        }
        return std::ranges::all_of(args, [&](const auto &arg) { return collect(arg); });
      }

      void advance(const std::vector<tf::Expr> &changes) {
        for(const auto &test: changes) {
          auto &truth = _tests.at(test);
          truth = test->context().Bool.value(!std::static_pointer_cast<tf::BoolValue>(truth)->value());
        }
      }

      tf::Value element(tf::Expr read) const {
        // A store chain is a sequence of conditional reads. Follow just
        // the selected branch instead of rebuilding the whole chain.
        auto &context = read->context();
        while(auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(read)) {
          if(app->$operator() != context.Bool.operators.ite.get()) { break; }
          const auto &args = app->arguments();
          auto test = _tests.find(args[0]);
          if(test == _tests.end()) { break; }
          read = args[std::static_pointer_cast<tf::BoolValue>(test->second)->value() ? 1 : 2];
        }
        if(read->is_literal()) { return literal(read); }
        auto value = literal(context.eval(read, _tests));
        if(!value) { throw tf::ModelEvaluationError("Array segment did not reduce to a constant"); }
        return value;
      }

    private:
      tf::Expr _index;
      std::unordered_map<tf::Expr, tf::Value> _tests;
    };

    // Other lambda models can still be evaluated pointwise on short,
    // concrete intervals. Never use a partial expansion as an aggregate.
    template<typename Visit>
    void enumerate(const tf::ArrayValue &array, const tf::Value &lower, const tf::Value &upper, Visit visit) {
      constexpr unsigned limit = 4096;
      if(!lower || !upper || integer(upper) - integer(lower) > limit) {
        throw tf::ModelEvaluationError("Cannot expand a nonconstant array model over this interval");
      }
      auto end = integer(upper);
      for(auto i = integer(lower); i < end; ++i) { visit(array.select(array.context().Int.value(i.get_str()))); }
    }

  } // namespace

  //*-- Evaluator
  Evaluator::Evaluator(tf::Value array) : _array(std::dynamic_pointer_cast<tf::ArrayValue>(array)) {
    if(!_array || !_array->index()->is_int() || !_array->element()->is_int()) {
      throw std::invalid_argument("Expected an array of integers indexed by integers");
    }
    auto &context = _array->context();
    auto index = context.fresh_constant("!index", context.Int.sort());
    auto read = _array->select(index);
    Partition partition(index);
    if(!partition.collect(read)) { return; }

    _segments.push_back({nullptr, nullptr, partition.element(read)});
    for(const auto &[cut, changes]: partition.cuts) {
      partition.advance(changes);
      auto next = partition.element(read);
      if(next->equals(_segments.back().element)) { continue; }
      auto boundary = context.Int.value(cut.get_str());
      _segments.back().upper = boundary;
      _segments.push_back({boundary, nullptr, std::move(next)});
    }
  }

  tf::Value Evaluator::value(tf::Value lower, tf::Value upper, tf::Value target) const {
    auto first = integer(lower), end = integer(upper);
    auto &numbers = _array->context().Int;
    if(end <= first) { return numbers.value("0"); }

    mpz_class result = 0;
    auto contribute = [&](const tf::Value &element, const mpz_class &length) {
      if(!target) {
        result += integer(element) * length;
      } else if(integer(element) == integer(target)) {
        result += length;
      }
    };
    if(_segments.empty()) {
      enumerate(*_array, lower, upper, [&](const auto &element) { contribute(element, 1); });
    } else {
      for(const auto &segment: _segments) {
        auto l = segment.lower ? std::max(first, integer(segment.lower)) : first;
        auto u = segment.upper ? std::min(end, integer(segment.upper)) : end;
        if(l < u) { contribute(segment.element, u - l); }
        if(u == end) { break; }
      }
    }
    return numbers.value(result.get_str());
  }

  tf::Expr Evaluator::aggregate(tf::Expr lower, tf::Expr upper, tf::Expr target) const {
    auto &context = _array->context();
    auto zero = context.Int.value("0")->expr();
    if(lower == upper) { return zero; }
    if(lower->is_literal() && upper->is_literal() && (!target || target->is_literal())) {
      return value(literal(lower), literal(upper), literal(target))->expr();
    }
    std::vector<tf::Expr> terms;
    if(_segments.empty()) {
      enumerate(*_array, literal(lower), literal(upper), [&](const auto &element) {
        auto hit = context.eq(target, element->expr());
        terms.push_back(context.ite(hit, context.Int.value("1")->expr(), zero));
      });
    } else {
      for(const auto &segment: _segments) {
        auto element = segment.element->expr();
        if(!target && element->sy_equals(zero)) { continue; }
        if(target && target->is_literal() && integer(segment.element) != integer(literal(target))) { continue; }
        if(segment.lower && segment.upper && integer(segment.upper) - integer(segment.lower) == 1) {
          auto index = segment.lower->expr();
          auto inside = context.And(context.le(lower, index), context.lt(index, upper));
          if(target && !target->is_literal()) { inside = context.And(inside, context.eq(element, target)); }
          terms.push_back(context.ite(inside, target ? context.Int.value("1")->expr() : element, zero));
          continue;
        }
        auto first = lower, end = upper;
        if(segment.lower) {
          auto start = segment.lower->expr();
          first = context.ite(context.lt(lower, start), start, lower);
        }
        if(segment.upper) {
          auto stop = segment.upper->expr();
          end = context.ite(context.lt(upper, stop), upper, stop);
        }
        auto inside = context.lt(first, end);
        auto amount = context.sub(end, first);
        if(target && !target->is_literal()) { inside = context.And(inside, context.eq(element, target)); }
        if(!target) { amount = context.mul(amount, element); }
        terms.push_back(context.ite(inside, amount, zero));
      }
    }
    return terms.empty() ? zero : context.simplify(context.add(std::move(terms)));
  }

} // namespace tapis::aggregation
