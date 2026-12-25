//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "signatures.hh"

#include <utility>
#include "../solver_scope.hh"

namespace tapis::diagramization {

  namespace tf = termface::core;

  namespace {

    using Terms = std::vector<tf::Expr>;
    using Signature = SignatureDiscovery::Signature;

    struct Cell {
      tf::Expr region;
      z3::expr label;
    };

    z3::expr combine(z3::context &context, bool universal, const std::vector<Cell> &cells,
                     const Signature *enabled = nullptr) {
      z3::expr_vector labels(context);
      for(std::size_t i = 0; i < cells.size(); ++i) {
        if(!enabled || (*enabled)[i]) { labels.push_back(cells[i].label); }
      }
      if(labels.empty()) { return context.bool_val(universal); }
      if(labels.size() == 1) { return labels[0]; }
      return universal ? z3::mk_and(labels) : z3::mk_or(labels);
    }

    std::vector<Cell> partition(tf::Solver &solver, const tf::Expr &domain, const Terms &tests,
                                const SignatureDiscovery::Label &label) {
      auto &context = solver.context();
      SolverScope scope(solver);
      solver.add(domain);
      std::vector<Cell> cells;
      while(true) {
        auto status = solver.check();
        if(status == tf::CheckResult::unsat) { break; }
        if(status == tf::CheckResult::unknown) { throw ice::SolverUnknown("undecided array observation"); }
        auto model = solver.model();
        Signature signature;
        Terms literals;
        for(const auto &test: tests) {
          auto value = std::static_pointer_cast<tf::BoolValue>(model->eval(test))->value();
          signature.push_back(value);
          literals.push_back(value ? test : context.Not(test));
        }
        auto region = literals.empty() ? context.Bool.True() : context.And(std::move(literals));
        cells.push_back({region, label(signature, model)});
        solver.add(context.Not(region));
      }
      return cells;
    }

  } // namespace

  //*-- SignatureDiscovery
  SignatureDiscovery::SignatureDiscovery(tf::Solver &solver, const std::vector<ArrayFamily> &prefix,
                                         const ice::DatapointValues &values)
      : _solver(solver), _context(solver.context()), _prefix(prefix) {
    auto &context = _context;
    auto domain = context.Bool.True();
    for(const auto &family: prefix) {
      domain = context.And(domain, context.eval(family.guard(context), values));
      _domains.push_back(domain);
    }
  }

  z3::expr SignatureDiscovery::classify(z3::context &context, const Terms &tests, const Label &label) const {
    auto cells = partition(_solver, _domains.back(), tests, label);
    // For each outer tuple, determine exactly which inner classes it can
    // reach. A single global list of witnesses would interchange forall
    // and exists. Only the index variables of this block are eliminated.
    for(auto depth = _prefix.size() - 1; depth > 0; --depth) {
      const auto &family = _prefix[depth];
      Terms reachable;
      for(const auto &cell: cells) {
        auto relation = _context.And(_domains[depth], cell.region);
        auto exists = _context.exists(family.variables(), std::move(relation));
        try {
          reachable.push_back(_solver.qe(exists));
        } catch(const std::logic_error &error) {
          throw ice::SolverUnknown(error.what());
        } catch(const std::runtime_error &error) { throw ice::SolverUnknown(error.what()); }
      }
      cells = partition(_solver, _domains[depth - 1], reachable, [&](const Signature &signature, const tf::Model &) {
        return combine(context, family.universal(), cells, &signature);
      });
    }
    return combine(context, _prefix.front().universal(), cells);
  }

} // namespace tapis::diagramization
