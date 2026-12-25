//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/dt/decision_tree.hh"

#include <algorithm>
#include <cmath>
#include <deque>
#include <memory>
#include <stdexcept>
#include <utility>

namespace tapis::dt {

  namespace tf = termface::core;

  namespace {

    using Tests = std::vector<const attributes::Attribute *>;
    using Signature = std::vector<bool>;
    using Partition = std::map<Signature, ice::Datapoints>;
    using Partitions = std::map<const Predicate *, Partition>;

    Partitions partition(const ice::DatapointSet &sample, const attributes::Attributes &attributes) {
      Partitions partitions;
      for(auto point: sample.datapoints()) {
        const auto &tests = attributes.at(point->predicate());
        Signature signature;
        signature.reserve(tests.size());
        for(auto test: tests) { signature.push_back(test->satisfied_by(point)); }
        partitions[point->predicate()][std::move(signature)].push_back(point);
      }
      return partitions;
    }

    // A tree must label each signature uniformly. Conversely, if these
    // equalities hold jointly, distinguishing all signatures always suffices.
    attributes::UnresolvedGroups constrain_signatures(ice::DatapointSet &trial, const Partitions &partitions) {
      attributes::UnresolvedGroups conflicts;
      std::vector<std::pair<const ice::Datapoint *, const ice::Datapoint *>> equalities;
      for(const auto &[predicate, partition]: partitions) {
        for(const auto &[signature, points]: partition) {
          if(points.size() < 2) { continue; }
          bool positive = false, negative = false;
          for(auto point: points) {
            auto label = trial.classification(point);
            positive |= label == ice::Classification::positive;
            negative |= label == ice::Classification::negative;
            if(point != points.front()) { equalities.emplace_back(points.front(), point); }
          }
          if(positive && negative) { conflicts[predicate].push_back(points); }
        }
      }
      if(!conflicts.empty() || trial.add_equalities(equalities)) { return conflicts; }

      // Implications can make several otherwise feasible groups incompatible.
      // Keep every candidate group separate, including across predicates.
      for(const auto &[predicate, partition]: partitions) {
        for(const auto &[signature, points]: partition) {
          if(points.size() > 1) { conflicts[predicate].push_back(points); }
        }
      }
      return conflicts;
    }

    // A preferred test can guard the root exactly when all rows failing
    // it can be negative together. This also accounts for dependencies
    // between different predicates and different existential witnesses.
    attributes::Attributes prefer(ice::DatapointSet &trial, Partitions &partitions, const attributes::Attributes &tests,
                                  const attributes::Preferences &preferences) {
      attributes::Attributes selected;
      for(const auto &group: preferences) {
        for(auto test: group) {
          auto &rows = partitions[test->predicate()];
          if(rows.empty()) { break; }
          const auto &available = tests.at(test->predicate());
          auto it = std::find(available.begin(), available.end(), test);
          if(it == available.end()) { continue; }
          auto index = it - available.begin();
          ice::Datapoints rejected;
          for(const auto &[signature, points]: rows) {
            if(!signature[index]) { rejected.push_back(points.front()); }
          }
          if(!trial.force(rejected, ice::Classification::negative)) { continue; }
          selected[test->predicate()].push_back(test);
          std::erase_if(rows, [&](const auto &row) { return !row.first[index]; });
          break;
        }
      }
      return selected;
    }

    //*-- Row
    /// Once the equalities hold, one representative carries the label of the
    /// entire group. Retain its multiplicity for the information gain.
    struct Row {
      const Signature &signature;
      const ice::Datapoint *representative;
      std::size_t weight;
    };

    //*-- Counts
    struct Counts {
      std::size_t positive = 0;
      std::size_t total = 0;

      //*- methods

      double weighted_entropy() const {
        if(positive == 0 || positive == total) { return 0; }
        double p = positive, n = total - positive;
        return -p * std::log2(p / total) - n * std::log2(n / total);
      }
    };

    std::size_t best_split(const std::vector<Row> &rows, const ice::DatapointSet &trial) {
      Counts parent;
      std::vector<Counts> satisfied(rows.front().signature.size());
      for(const auto &row: rows) {
        // Score unknowns like negatives in both branches. Only the solver
        // can commit a label, and earlier leaves may have forced it already.
        auto positive = trial.classification(row.representative) == ice::Classification::positive ? row.weight : 0;
        parent.positive += positive;
        parent.total += row.weight;
        for(std::size_t i = 0; i < satisfied.size(); ++i) {
          if(row.signature[i]) {
            satisfied[i].positive += positive;
            satisfied[i].total += row.weight;
          }
        }
      }

      // The parent entropy is fixed. Minimize the weighted child entropy,
      // accepting real zero-gain splits (e.g. XOR) and skipping constant tests.
      std::optional<std::size_t> best;
      double minimum = 0;
      for(std::size_t i = 0; i < satisfied.size(); ++i) {
        const auto &yes = satisfied[i];
        if(yes.total == 0 || yes.total == parent.total) { continue; }
        Counts no{parent.positive - yes.positive, parent.total - yes.total};
        double score = yes.weighted_entropy() + no.weighted_entropy();
        if(!best || score < minimum) {
          best = i;
          minimum = score;
          if(score == 0) { break; }
        }
      }
      // A single signature always admits a uniform label in a satisfiable trial.
      if(!best) { throw std::logic_error("Mixed leaf has no distinguishing attribute"); }
      return *best;
    }

    //*-- Node
    class Node {
    public:
      explicit Node(const Tests &tests) : _tests(tests) {}

      //*- methods

      void populate(const Partition &partition) {
        for(const auto &[signature, points]: partition) { _rows.push_back({signature, points.front(), points.size()}); }
      }

      bool close(ice::DatapointSet &trial) {
        ice::Datapoints unknown;
        bool positive = false, negative = false;
        for(const auto &row: _rows) {
          auto label = trial.classification(row.representative);
          if(label == ice::Classification::unknown) { unknown.push_back(row.representative); }
          positive |= label == ice::Classification::positive;
          negative |= label == ice::Classification::negative;
          if(positive && negative) { return false; }
        }

        // All unknown representatives in the leaf must admit the same label
        // simultaneously, under the decisions made for every other predicate.
        if(!negative && (unknown.empty() || trial.force(unknown, ice::Classification::positive))) {
          _label = ice::Classification::positive;
          return true;
        }
        if(!positive && (unknown.empty() || trial.force(unknown, ice::Classification::negative))) {
          _label = ice::Classification::negative;
          return true;
        }
        return false;
      }

      std::pair<Node &, Node &> split(const ice::DatapointSet &trial) {
        auto index = best_split(_rows, trial);
        _test = _tests[index];
        _yes = std::make_unique<Node>(_tests);
        _no = std::make_unique<Node>(_tests);
        for(const auto &row: _rows) {
          auto &child = row.signature[index] ? _yes : _no;
          child->_rows.push_back(row);
        }
        _rows.clear();
        return {*_yes, *_no};
      }

      tf::Expr formula(tf::Context &context) const {
        if(_label == ice::Classification::positive) { return context.Bool.True(); }
        if(_label == ice::Classification::negative) { return context.Bool.False(); }
        auto test = _test->constraint();
        // Eliminate constant branches directly. For example, a true left
        // branch yields (test or right), with no second occurrence of test.
        auto yes = _yes->formula(context);
        auto no = _no->formula(context);
        if(_yes->_label == ice::Classification::positive) { return context.Or(test, no); }
        if(_no->_label == ice::Classification::positive) { return context.Or(context.Not(test), yes); }
        if(_yes->_label == ice::Classification::negative) { return context.And(context.Not(test), no); }
        if(_no->_label == ice::Classification::negative) { return context.And(test, yes); }
        return context.Or(context.And(test, yes), context.And(context.Not(test), no));
      }

    private:
      const Tests &_tests;
      std::vector<Row> _rows;
      ice::Classification _label = ice::Classification::unknown;
      const attributes::Attribute *_test = nullptr;
      std::unique_ptr<Node> _yes, _no;
    };

  } // namespace

  //*-- DecisionTree
  TreeResult DecisionTree::learn(ice::DatapointSet &sample, const attributes::Attributes &attributes,
                                 const attributes::Preferences &preferences) const {
    if(!sample.is_consistent()) { return InconsistentSample{}; }

    auto partitions = partition(sample, attributes);
    auto trial = sample.working_copy();
    auto conflicts = constrain_signatures(trial, partitions);
    if(!conflicts.empty()) { return conflicts; }
    auto guards = prefer(trial, partitions, attributes, preferences);

    // Close all feasible leaves before choosing the next split. A failed
    // uniform choice stays impossible as the trial gains constraints.
    std::map<const Predicate *, Node> roots;
    std::deque<Node *> pending;
    auto schedule = [&](Node &node) {
      if(!node.close(trial)) { pending.push_back(&node); }
    };
    for(const auto &[predicate, tests]: attributes) {
      auto &root = roots.try_emplace(predicate, tests).first->second;
      root.populate(partitions[predicate]);
      schedule(root);
    }
    while(!pending.empty()) {
      auto [yes, no] = pending.front()->split(trial);
      pending.pop_front();
      schedule(yes);
      schedule(no);
    }

    TreeFormulas formulas;
    using Rule = tf::Simplification;
    for(const auto &[predicate, root]: roots) {
      auto &context = predicate->symbol()->context();
      auto formula = root.formula(context);
      if(auto it = guards.find(predicate); it != guards.end()) {
        for(auto guard: it->second) { formula = context.And(guard->constraint(), formula); }
      }
      formulas.emplace(predicate, context.simplify(formula, {Rule::neutral_elements, Rule::absorbing_elements,
                                                             Rule::associative_flatten}));
    }
    return formulas;
  }

} // namespace tapis::dt
