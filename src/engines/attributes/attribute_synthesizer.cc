//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/attributes/attribute_synthesizer.hh"

#include <algorithm>
#include <utility>
#include "tapis/engines/attributes/pattern_enumerator.hh"
#include "tapis/engines/hornice/qdt/quantifier.hh"

namespace tapis::HornICE::qdt {

  //*-- AttributeSynthesizer
  AttributeSynthesizer::AttributeSynthesizer(QuantifierManager &quantifiers, const LearningViews &views)
      : _quantifiers(quantifiers), _program(quantifiers.problem()) {
    reset(views);
  }

  void AttributeSynthesizer::reset(const LearningViews &views) {
    _enumerators.clear();
    _manager.reset(views);
    auto &context = _quantifiers.context();
    for(const auto &[predicate, view]: views) {
      auto projected = _program.project(predicate, view, _quantifiers);
      for(const auto &property: projected.properties) { _manager.get_attribute(predicate, property); }

      // Only domains with further batches need to survive seeding.
      auto &active = _enumerators[predicate];
      auto seed = [&](EnumerationTerms::Enumerators &domains) {
        for(auto &domain: domains) {
          if(domain->has_terminated()) { continue; }
          domain->enumerate();
          if(!domain->has_terminated()) { active.push_back(std::move(domain)); }
        }
      };

      // The tree breaks ties in insertion order. Program patterns come
      // after the index domains and before the data domains.
      EnumerationTerms terms(view, context, std::move(projected.indices));
      EnumerationTerms::Enumerators indices, data;
      terms.create_enumerators(predicate, _manager, context, indices, data);
      seed(indices);
      for(const auto &pattern: _program.patterns()) {
        if((!pattern.indices.empty() && terms.indices().empty()) || (!pattern.data.empty() && terms.data().empty())) {
          continue;
        }
        PatternEnumerator(pattern, predicate, terms, _manager, context).enumerate();
      }
      seed(data);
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
