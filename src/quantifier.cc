//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/quantifier.hh"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include "tapis/diagramization/array_family.hh"
#include "tapis/options.hh"

namespace tapis {

  namespace tf = termface::core;

  static bool observes_array(const Predicate *predicate, std::size_t i) {
    if(predicate->parameter_info(i).is_shadow && get_options().ice.qdt.abstract_summary_input_arrays) { return false; }
    const auto &sort = predicate->parameters()[i]->sort();
    return sort->is_sized_array() || sort->is_array();
  }

  //*-- QuantifierInfo
  tf::Expr QuantifierInfo::read() const {
    auto &context = array->context();
    if(!length) { return context.select(array, quantifier); }
    auto fallback = accessor->sort()->is_bool() ? context.Bool.False() : context.Int.value("0")->expr();
    return context.SizedArray.select(array, quantifier, fallback);
  }

  //*-- QuantifierManager
  QuantifierManager::QuantifierManager(const Problem &problem, unsigned long count)
      : QuantifierManager(problem, count, get_options().ice.qdt.quantification) {}

  QuantifierManager::QuantifierManager(const Problem &problem, unsigned long count, const QuantificationPlan &plan)
      : _problem(problem), _connective(plan.connective) {
    auto prepare = [&](const QuantificationPlan::Prefix &prefix, std::vector<QuantifierBlock> &blocks) {
      for(const auto &spec: prefix) {
        auto &block = blocks.emplace_back(spec);
        auto missing = spec.arrays;
        for(const auto &predicate: problem.predicates()) {
          block._indices.try_emplace(&predicate);
          for(std::size_t i = 0; i < predicate.parameters().size(); ++i) {
            if(observes_array(&predicate, i)) { missing.erase(predicate.parameter_info(i).name); }
          }
        }
        if(!missing.empty()) {
          throw std::invalid_argument("Unknown observed array '" + *missing.begin() + "' for --quantification");
        }
      }
    };
    prepare(plan.left, _left);
    prepare(plan.right, _right);
    add_indices(count, true);
  }

  std::size_t QuantifierManager::depth() const { return std::max(_left.size(), _right.size()); }

  const QuantifierBlock *QuantifierManager::block(std::size_t depth, bool right) const {
    const auto &prefix = right ? _right : _left;
    return depth < prefix.size() ? &prefix[depth] : nullptr;
  }

  bool QuantifierManager::can_quantify(const Predicate *predicate) const {
    for(std::size_t i = 0; i < predicate->parameters().size(); ++i) {
      if(!observes_array(predicate, i)) { continue; }
      const auto &name = predicate->parameter_info(i).name;
      for(auto prefix: {&_left, &_right}) {
        for(const auto &block: *prefix) {
          if(block.selects(name)) { return true; }
        }
      }
    }
    return false;
  }

  void QuantifierManager::increase(unsigned long count) { add_indices(count, false); }

  void QuantifierManager::add_indices(unsigned long count, bool inject) {
    _width += count;
    for(const auto &declaration: _problem.predicates()) {
      auto predicate = &declaration;
      auto &indices = _quantifiers[predicate];
      auto &accesses = _injected_access_variables[predicate];
      const auto &parameters = predicate->parameters();
      for(std::size_t i = 0; i < parameters.size(); ++i) {
        const auto &array = parameters[i];
        const auto &info = predicate->parameter_info(i);
        if(!observes_array(predicate, i)) { continue; }
        tf::Sort element;
        if(auto sort = std::dynamic_pointer_cast<tf::ArraySort>(array->sort())) {
          element = sort->element();
          if(!sort->index()->is_int() || (!element->is_int() && !element->is_bool())) {
            throw std::invalid_argument("Expected Int indices and Int or Bool elements in " + predicate->name());
          }
          _native_arrays = true;
        } else {
          element = std::static_pointer_cast<tf::SizedArraySort>(array->sort())->element();
        }

        auto access = [&](const tf::Expr &index, const std::string &name) {
          auto accessor = context().constant("!" + info.name + name + "@0", element);
          auto &entry = _storage.emplace_back(std::make_unique<QuantifierInfo>());
          *entry = {index, accessor, predicate, array, predicate->length(i)};
          return entry.get();
        };
        // Branches at the same depth can share observations. Different depths
        // must always have distinct variables, even when they read the same array.
        for(std::size_t level = 0; level < depth(); ++level) {
          auto left = level < _left.size() && _left[level].selects(info.name);
          auto right = level < _right.size() && _right[level].selects(info.name);
          if(!left && !right) { continue; }
          for(unsigned long j = 0; j < count; ++j) {
            auto name = "!k" + std::to_string(_qc++);
            auto qi = access(context().Int.constant(name + "@0"), name);
            indices.push_back(qi);
            if(left) { _left[level]._indices.at(predicate).push_back(qi); }
            if(right) { _right[level]._indices.at(predicate).push_back(qi); }
          }
        }

        // Accesses at existing scalar indices are independent of refinement.
        if(inject) {
          for(std::size_t j = 0; j < parameters.size(); ++j) {
            if(parameters[j]->sort()->is_int() && is_index_candidate(predicate->parameter_buckets().at(j))) {
              accesses.push_back(access(parameters[j], "!" + predicate->parameter_info(j).name));
            }
          }
        }
      }
    }
  }

  tf::Expr QuantifierManager::quantify(const Predicate *predicate, tf::Expr body) const {
    if(_left.empty()) { return quantify_block(predicate, std::move(body), {}, tf::Quantifier::forall); }
    for(auto it = _left.rbegin(); it != _left.rend(); ++it) {
      body = quantify_block(predicate, std::move(body), it->indices(predicate), it->kind());
    }
    return body;
  }

  tf::Expr QuantifierManager::quantify(const Predicate *predicate, tf::Expr body, tf::Quantifier kind,
                                       bool only_substitute) const {
    if(_left.empty()) { return quantify_block(predicate, std::move(body), {}, kind, only_substitute); }
    return quantify_block(predicate, std::move(body), _left.front().indices(predicate), kind, only_substitute);
  }

  tf::Expr QuantifierManager::quantify_block(const Predicate *predicate, tf::Expr body,
                                             const QuantifierIndices &indices, tf::Quantifier kind,
                                             bool only_substitute) const {
    std::unordered_map<tf::Expr, tf::Expr> substitutions;
    for(auto accesses: {&indices, &injected_accesses(predicate)}) {
      for(auto qi: *accesses) { substitutions.emplace(qi->accessor, qi->read()); }
    }
    if(!substitutions.empty()) { body = context().substitute_free_constants(body, std::move(substitutions)); }
    if(only_substitute || indices.empty()) { return body; }
    const bool universal = kind == tf::Quantifier::forall;
    auto zero = context().Int.value("0")->expr();
    auto free = context().free_variables(body);
    if(std::none_of(indices.begin(), indices.end(),
                    [&](auto qi) { return std::find(free.begin(), free.end(), qi->quantifier) != free.end(); })) {
      // Even an index-independent classifier must respect empty domains.
      // An ordered tuple exists exactly when every participating array is nonempty.
      if(body->sy_equals(context().Bool.value(universal)->expr())) { return body; }
      std::vector<tf::Expr> nonempty;
      std::unordered_set<tf::Expr> arrays;
      for(auto qi: indices) {
        if(qi->length && arrays.insert(qi->array).second) { nonempty.push_back(context().lt(zero, qi->length)); }
      }
      if(nonempty.empty()) { return body; }
      auto domain = context().And(std::move(nonempty));
      return universal ? context().implies(domain, body) : context().And(domain, body);
    }

    diagramization::ArrayFamily family(indices, kind);
    auto guard = family.guard(context());
    if(!guard->sy_equals(context().Bool.True())) {
      body = universal ? context().implies(guard, body) : context().And(guard, body);
    }
    return universal ? context().forall(family.variables(), body) : context().exists(family.variables(), body);
  }

} // namespace tapis
