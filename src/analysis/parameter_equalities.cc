//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/analysis/parameter_equalities.hh"

#include <algorithm>
#include <iterator>
#include <map>
#include <numeric>
#include <set>
#include <unordered_map>
#include <utility>
#include "termface/core/context.hh"

namespace tapis::analysis {

  namespace tf = termface::core;

  namespace {

    //*-- LinearForm
    struct LinearForm {
      std::map<std::size_t, tf::Expr> coefficients;
      tf::Expr constant;
    };

    //*-- EqualityAnalysis
    class EqualityAnalysis {
    public:
      EqualityAnalysis(const std::vector<tf::Expr> &parameters, tf::Context &context)
          : _context(context),
            _zero(context.Int.value("0")->expr()),
            _one(context.Int.value("1")->expr()),
            _minus_one(context.Int.value("-1")->expr()),
            _parents(parameters.size()) {
        std::iota(_parents.begin(), _parents.end(), 0);
        for(std::size_t i = 0; i < parameters.size(); ++i) {
          if(parameters[i]->sort()->is_int()) {
            _positions.emplace(_key(parameters[i]), i);
          }
        }
      }

      //*- methods

      std::vector<std::size_t> run(const tf::Expr &invariant) {
        std::vector<tf::Expr> pending{invariant};
        while(!pending.empty()) {
          auto formula = pending.back();
          pending.pop_back();
          if(formula->sy_equals(_context.Bool.False())) {
            // An unreachable predicate provides no useful equality evidence.
            std::iota(_parents.begin(), _parents.end(), 0);
            return std::move(_parents);
          }
          auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(formula);
          if(!app) {
            continue;
          }
          auto op = app->$operator();
          const auto &args = app->arguments();
          if(op == _context.Bool.operators.And.get()) {
            pending.insert(pending.end(), args.begin(), args.end());
          } else if(op == _context.Bool.operators.eq.get() || op == _context.Int.operators.le.get() ||
                    op == _context.Int.operators.ge.get()) {
            for(std::size_t i = 1; i < args.size(); ++i) {
              _collect(op, args.front(), args[i]);
            }
          }
        }
        for(std::size_t i = 0; i < _parents.size(); ++i) {
          _parents[i] = _find(i);
        }
        return std::move(_parents);
      }

    private:
      tf::Context &_context;
      tf::Expr _zero, _one, _minus_one;
      std::vector<std::size_t> _parents;
      std::unordered_map<tf::Expr, std::size_t> _positions;
      std::set<std::pair<std::size_t, std::size_t>> _bounds;

      //*- methods

      // Distinct size(a) applications share a dimension only for the same array symbol.
      tf::Expr _key(const tf::Expr &term) const {
        auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(term);
        if(app && app->$operator() == _context.SizedArray.operators.size.get()) {
          return app->arguments().front();
        }
        return term;
      }

      std::size_t _find(std::size_t i) {
        while(_parents[i] != i) {
          _parents[i] = _parents[_parents[i]];
          i = _parents[i];
        }
        return i;
      }

      // Add factor * term. Termface leaves overflowing arithmetic symbolic,
      // in which case we discard the entire comparison.
      bool _accumulate(LinearForm &form, const tf::Expr &term, tf::Expr factor) const {
        if(term->is_literal()) {
          form.constant = _context.eval(_context.add(form.constant, _context.mul(factor, term)));
          return form.constant->is_literal();
        }
        if(auto it = _positions.find(_key(term)); term->sort()->is_int() && it != _positions.end()) {
          auto [entry, inserted] = form.coefficients.try_emplace(it->second, factor);
          if(!inserted) {
            entry->second = _context.eval(_context.add(entry->second, factor));
            if(!entry->second->is_literal()) {
              return false;
            }
          }
          if(entry->second->sy_equals(_zero)) {
            form.coefficients.erase(entry);
          }
          return true;
        }
        auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(term);
        if(!app) {
          return false;
        }
        auto op = app->$operator();
        const auto &args = app->arguments();
        const auto &ops = _context.Int.operators;
        if(op == ops.mul.get()) {
          tf::Expr operand;
          for(const auto &arg: args) {
            if(arg->is_literal()) {
              factor = _context.eval(_context.mul(factor, arg));
              if(!factor->is_literal()) {
                return false;
              }
            } else if(operand) {
              return false;
            } else {
              operand = arg;
            }
          }
          return _accumulate(form, operand ? operand : _one, factor);
        }
        if(op != ops.add.get() && op != ops.sub.get() && op != ops.neg.get()) {
          return false;
        }
        for(std::size_t i = 0; i < args.size(); ++i) {
          bool negate = op == ops.neg.get() || (op == ops.sub.get() && i > 0);
          auto scale = negate ? _context.eval(_context.neg(factor)) : factor;
          if(!scale->is_literal() || !_accumulate(form, args[i], scale)) {
            return false;
          }
        }
        return true;
      }

      void _collect(const tf::Operator *op, const tf::Expr &left, const tf::Expr &right) {
        LinearForm form{{}, _zero};
        if(!left->sort()->is_int() || !_accumulate(form, left, _one) || !_accumulate(form, right, _minus_one) ||
           !form.constant->sy_equals(_zero) || form.coefficients.size() != 2) {
          return;
        }
        auto first = form.coefficients.begin();
        auto second = std::next(first);
        if(!_context.eval(_context.add(first->second, second->second))->sy_equals(_zero)) {
          return;
        }
        // The comparison has the form c * (x - y) ⋈ 0, with c nonzero.
        auto x = first->first;
        auto y = second->first;
        if(op != _context.Bool.operators.eq.get()) {
          auto positive = _context.eval(_context.gt(first->second, _zero));
          if(!positive->is_literal()) {
            return;
          }
          if(positive->sy_equals(_context.Bool.True()) == (op == _context.Int.operators.ge.get())) {
            std::swap(x, y);
          }
          _bounds.emplace(x, y);
          if(!_bounds.contains({y, x})) {
            return;
          }
        }
        x = _find(x);
        y = _find(y);
        _parents[std::max(x, y)] = std::min(x, y);
      }
    };

  }

  //*-- parameter_equalities()
  std::vector<std::size_t> parameter_equalities(const std::vector<tf::Expr> &parameters, const tf::Expr &invariant) {
    return EqualityAnalysis(parameters, invariant->context()).run(invariant);
  }

}
