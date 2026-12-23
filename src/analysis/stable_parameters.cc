//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/analysis/stable_parameters.hh"

#include <algorithm>
#include <map>
#include <numeric>
#include <stdexcept>
#include <unordered_map>

namespace tapis::analysis {

  namespace tf = termface::core;

  namespace {

    //*-- Partition
    // The same union-find represents clause-local term equalities and the flow
    // between predicate positions. Keeping the two universes separate prevents
    // equalities from one clause from becoming assumptions in another clause.
    class Partition {
    public:
      explicit Partition(std::size_t size = 0) : _parents(size), _ranks(size, 0) {
        std::iota(_parents.begin(), _parents.end(), 0);
      }

      //*- methods

      std::size_t add() {
        auto index = _parents.size();
        _parents.push_back(index);
        _ranks.push_back(0);
        return index;
      }

      std::size_t find(std::size_t index) {
        if(_parents[index] != index) _parents[index] = find(_parents[index]);
        return _parents[index];
      }

      void merge(std::size_t left, std::size_t right) {
        left = find(left);
        right = find(right);
        if(left == right) return;
        if(_ranks[left] < _ranks[right]) std::swap(left, right);
        _parents[right] = left;
        if(_ranks[left] == _ranks[right]) ++_ranks[left];
      }

    private:
      std::vector<std::size_t> _parents;
      std::vector<unsigned> _ranks;
    };

    //*-- Equalities
    class Equalities {
    public:
      //*- methods

      void assume(const tf::Expr &guard) {
        auto operation = std::dynamic_pointer_cast<tf::OpAppExpr>(guard);
        if(operation == nullptr) return;
        if(operation->$operator() == guard->context().Bool.operators.And.get()) {
          for(const auto &argument: operation->arguments()) assume(argument);
        } else if(operation->$operator() == guard->context().Bool.operators.eq.get()) {
          const auto &arguments = operation->arguments();
          for(std::size_t i = 1; i < arguments.size(); ++i) {
            _partition.merge(_index(arguments.front()), _index(arguments[i]));
          }
        }
        // Only unconditional equalities are assumptions. In particular, do not
        // descend into disjunctions, negations, or quantified array properties.
      }

      bool equal(const tf::Expr &left, const tf::Expr &right) {
        // Constants are compared by identity, not spelling: opened universal
        // binders can contain distinct variables with the same printed name.
        return left == right || _partition.find(_index(left)) == _partition.find(_index(right));
      }

    private:
      Partition _partition;
      std::unordered_map<tf::Expr, std::size_t> _indices;

      //*- methods

      std::size_t _index(const tf::Expr &expr) {
        auto [found, inserted] = _indices.emplace(expr, _indices.size());
        if(inserted) _partition.add();
        return found->second;
      }
    };

    //*-- Flow
    struct Flow {
      std::size_t head;
      std::vector<std::size_t> bodies;
      // For each body occurrence, pairs of equal head/body argument positions.
      std::vector<std::vector<std::pair<std::size_t, std::size_t>>> equalities;
    };

    bool preserves(const Flow &flow, const std::vector<std::vector<std::size_t>> &positions) {
      const auto &head = positions[flow.head];
      for(std::size_t b = 0; b < flow.bodies.size(); ++b) {
        const auto &body = positions[flow.bodies[b]];
        if(body.size() != head.size()) continue;
        bool equal = true;
        for(std::size_t i = 0; i < head.size(); ++i) {
          equal &= std::ranges::find(flow.equalities[b], std::pair{head[i], body[i]}) != flow.equalities[b].end();
        }
        if(equal) return true;
      }
      return false;
    }

  } // namespace

  //*-- stable_parameters()
  StableParameters stable_parameters(const Problem &problem) {
    const auto &predicates = problem.predicates();
    std::unordered_map<tf::Expr, std::size_t> indices;
    std::vector<std::size_t> offsets{0};
    for(std::size_t p = 0; p < predicates.size(); ++p) {
      indices.emplace(predicates[p].symbol(), p);
      offsets.push_back(offsets.back() + predicates[p].parameters().size());
    }
    auto index = [&](const tf::Expr &atom) { return indices.at(problem.predicate_of(atom).symbol()); };

    // First connect equal argument positions across transitions. These connections
    // propose a common parameter, including permutations between signatures. They
    // are not preservation proofs: another rule may modify the proposed parameter.
    Partition parameters(offsets.back());
    std::vector<Flow> flows;
    for(const auto &assertion: problem.assertions()) {
      if(!assertion.chc()) throw std::invalid_argument("Stable parameter analysis requires Horn clauses");
      const auto &clause = *assertion.chc();
      Flow flow{clause.is_query() ? predicates.size() : index(clause.head), {}, {}};
      if(!clause.is_query()) {
        Equalities equalities;
        equalities.assume(clause.guard);
        const auto &head = arguments_of(clause.head);
        for(const auto &atom: clause.body) {
          const auto &body = arguments_of(atom);
          auto p = index(atom);
          flow.bodies.push_back(p);
          auto &links = flow.equalities.emplace_back();
          for(std::size_t h = 0; h < head.size(); ++h) {
            for(std::size_t b = 0; b < body.size(); ++b) {
              if(!head[h]->sort()->equals(body[b]->sort()) || !equalities.equal(head[h], body[b])) continue;
              links.emplace_back(h, b);
              parameters.merge(offsets[flow.head] + h, offsets[p] + b);
            }
          }
        }
      }
      flows.push_back(std::move(flow));
    }

    std::map<std::size_t, std::vector<std::pair<std::size_t, std::size_t>>> classes;
    for(std::size_t p = 0; p < predicates.size(); ++p) {
      for(std::size_t a = 0; a < predicates[p].parameters().size(); ++a) {
        classes[parameters.find(offsets[p] + a)].emplace_back(p, a);
      }
    }
    auto valid = [&](const std::vector<std::vector<std::size_t>> &positions, std::vector<std::size_t> &preserved) {
      for(std::size_t c = 0; c < flows.size(); ++c) {
        const auto &flow = flows[c];
        if(flow.head == predicates.size() || positions[flow.head].empty()) continue;
        bool internal = std::ranges::any_of(flow.bodies, [&](auto p) { return !positions[p].empty(); });
        if(!internal) continue; // Entry rules establish the shared predicate instead.
        if(!preserves(flow, positions)) return false;
        preserved.push_back(c);
      }
      return true;
    };

    // Reject ambiguous classes containing two positions of the same predicate.
    // Remove predicates that modify the proposed parameter, until the remaining
    // region preserves it. An earlier writer must not prevent sharing between
    // later readers: its outgoing edges become entries that establish H.
    std::map<std::vector<std::size_t>, StableParameterGroup> candidates;
    for(const auto &[root, members]: classes) {
      if(members.size() < 2) continue;
      std::vector<std::size_t> family;
      std::vector<std::vector<std::size_t>> positions(predicates.size());
      bool ambiguous = false;
      for(auto [p, a]: members) {
        if(!positions[p].empty()) {
          ambiguous = true;
          break;
        }
        positions[p].push_back(a);
      }
      if(ambiguous) continue;
      bool changed;
      do {
        changed = false;
        for(const auto &flow: flows) {
          if(flow.head == predicates.size() || positions[flow.head].empty()) continue;
          bool internal = std::ranges::any_of(flow.bodies, [&](auto p) { return !positions[p].empty(); });
          if(internal && !preserves(flow, positions)) {
            positions[flow.head].clear();
            changed = true;
          }
        }
      } while(changed);
      for(auto [p, a]: members) {
        if(!positions[p].empty()) { family.push_back(p); }
      }
      if(family.size() < 2) continue;
      auto &group = candidates[family];
      if(group.predicates.empty()) {
        for(auto p: family) { group.predicates.push_back({predicates[p].symbol(), {}}); }
      }
      for(std::size_t i = 0; i < family.size(); ++i) {
        group.predicates[i].positions.push_back(positions[family[i]].front());
      }
    }

    // Include parameters preserved in a larger region too. For example, an array
    // may become stable after initialization while its length was always stable.
    // Their joint factor must be able to express a quantified property bounded by
    // that length, rather than split the array and length into independent factors.
    for(auto &[family, group]: candidates) {
      for(const auto &[other_family, other]: candidates) {
        if(family == other_family || !std::ranges::includes(other_family, family)) continue;
        auto symbol = group.predicates.front().symbol;
        const auto &first = *std::ranges::find(other.predicates, symbol, &StableParameterMapping::symbol);
        for(std::size_t c = 0; c < first.positions.size(); ++c) {
          if(std::ranges::find(group.predicates.front().positions, first.positions[c]) !=
             group.predicates.front().positions.end()) {
            continue;
          }
          for(auto &mapping: group.predicates) {
            auto source = std::ranges::find(other.predicates, mapping.symbol, &StableParameterMapping::symbol);
            mapping.positions.push_back(source->positions[c]);
          }
        }
      }
    }
    std::vector<std::vector<std::size_t>> families;
    for(const auto &[family, group]: candidates) families.push_back(family);
    // Prefer richer tuples, then larger families, with one factor per predicate.
    std::ranges::sort(families, [&](const auto &left, const auto &right) {
      auto l = candidates.at(left).predicates.front().positions.size();
      auto r = candidates.at(right).predicates.front().positions.size();
      if(l != r) return l > r;
      if(left.size() != right.size()) return left.size() > right.size();
      return left < right;
    });
    StableParameters groups;
    std::vector<bool> used(predicates.size(), false);
    for(const auto &family: families) {
      auto &group = candidates.at(family);
      if(std::ranges::any_of(family, [&](auto p) { return used[p]; })) continue;
      std::vector<std::vector<std::size_t>> positions(predicates.size());
      // Canonicalize the tuple by the first predicate's argument order, rather
      // than the incidental representatives selected by union-find.
      auto order = group.predicates.front().positions;
      std::vector<std::size_t> columns(order.size());
      std::iota(columns.begin(), columns.end(), 0);
      std::ranges::sort(columns, [&](auto left, auto right) { return order[left] < order[right]; });
      for(auto &mapping: group.predicates) {
        auto original = mapping.positions;
        for(std::size_t i = 0; i < columns.size(); ++i) mapping.positions[i] = original[columns[i]];
      }
      for(std::size_t i = 0; i < family.size(); ++i) positions[family[i]] = group.predicates[i].positions;
      // A nonlinear rule must inherit the entire tuple from one occurrence.
      // Taking x from P(x,...) and y from P(...,y) does not preserve an arbitrary
      // relation H(x,y). Reject that combination rather than assume independence.
      if(!valid(positions, group.preserved_clauses)) continue;
      for(auto p: family) used[p] = true;
      groups.push_back(std::move(group));
    }
    return groups;
  }

} // namespace tapis::analysis
