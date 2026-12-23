//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/hornice/qdt/general_qdt/classifier.hh"

#include <cmath>
#include <deque>
#include <iostream>
#include <list>
#include <utility>
#include "rope.hh"
#include "tapis/engines/attributes/new_attr_synthesizer.hh"

namespace tapis::HornICE::qdt::GeneralQDT {

  //*-- DTNode
  class DTNode {
  public:
    //*- properties

    Classification label = Classification::unknown;
    const Attribute *attribute = nullptr;
    Datapoints points;
    std::unique_ptr<DTNode> left;
    std::unique_ptr<DTNode> right;
    std::pair<std::list<const Attribute *>, std::list<const Attribute *>> attributes;

    //*- methods

    termface::core::Expr to_formula(termface::core::Context &context) const {
      if(label == Classification::positive) {
        return context.Bool.True();
      } else if(label == Classification::negative) {
        return context.Bool.False();
      }
      auto test = attribute->constraint();
      return context.Or(context.And(test, left->to_formula(context)),
                        context.And(context.Not(test), right->to_formula(context)));
    }
  };

  //*-- Classifier
  Classifier::Classifier(std::set<const Predicate *> predicates,
                         QuantifierManager &quantifier_manager)
      : qdt::Classifier(std::move(predicates), quantifier_manager) {}

  Classifier::~Classifier() = default;

  void Classifier::resetup_attributes(const LearningViews &views) {
    // Each set of quantifiers has its own attributes and cached datapoint evaluations.
    _attr_synthesizer = std::make_unique<NewAttributeSynthesizer>(quantifier_manager());
    _attr_synthesizer->set_context(&quantifier_manager().context());
    _attr_synthesizer->set_predicate(predicates());
    _attr_synthesizer->setup(views);
  }

  std::optional<std::unordered_map<const Predicate *, termface::core::Expr>>
  Classifier::classify(DatapointSet &sample) {
    do {
      // Roll back both the attribute equalities and any tree decisions on exit.
      auto working_set = sample.working_copy();
      if(are_attributes_sufficient(working_set)) {
        return learn(working_set);
      }
    } while(_attr_synthesizer->generate_attributes());
    return std::nullopt;
  }

  bool Classifier::are_attributes_sufficient(DatapointSet &working_set) {
    // Every tree built from these attributes must give indistinguishable points
    // the same label. One equality per non-representative suffices.
    std::vector<std::pair<const Datapoint *, const Datapoint *>> equalities;
    for(auto predicate: predicates()) {
      std::map<std::vector<bool>, const Datapoint *> representatives;
      auto attributes = _attr_synthesizer->attributes(predicate);
      for(auto point: working_set.datapoints()) {
        if(point->predicate() != predicate) {
          continue;
        }
        std::vector<bool> signature;
        signature.reserve(attributes.first.size() + attributes.second.size());
        for(auto attr: rope::add(attributes.first, attributes.second)) {
          signature.push_back(attr->satisfied_by(point));
        }
        auto [it, inserted] = representatives.emplace(std::move(signature), point);
        if(!inserted) {
          equalities.emplace_back(it->second, point);
        }
      }
    }
    return equalities.empty() || working_set.add_equalities(equalities);
  }

  std::optional<std::unordered_map<const Predicate *, termface::core::Expr>>
  Classifier::learn(DatapointSet &working_set) {
    std::map<const Predicate *, DTNode> roots;
    std::deque<DTNode *> leaves;
    for(auto predicate: predicates()) {
      auto &root = roots[predicate];
      auto attributes = _attr_synthesizer->attributes(predicate);
      root.attributes.first.assign(attributes.first.begin(), attributes.first.end());
      root.attributes.second.assign(attributes.second.begin(), attributes.second.end());
      // Resolve equal gains in enumeration order, independent of allocation addresses.
      auto by_order = [](auto a, auto b) {
        return a->order() < b->order();
      };
      root.attributes.first.sort(by_order);
      root.attributes.second.sort(by_order);
      leaves.push_back(&root);
    }
    for(auto point: working_set.datapoints()) {
      roots.at(point->predicate()).points.push_back(point);
    }

    while(!leaves.empty()) {
      auto leaf = leaves.front();
      leaves.pop_front();

      // Decisions on earlier leaves can force labels in this one.
      Datapoints pos, neg, unclass;
      for(auto point: leaf->points) {
        switch(working_set.classification(point)) {
          case Classification::positive:
            pos.push_back(point);
            break;
          case Classification::negative:
            neg.push_back(point);
            break;
          case Classification::unknown:
            unclass.push_back(point);
            break;
        }
      }

      if(neg.empty() && (unclass.empty() || working_set.force(unclass, Classification::positive))) {
        leaf->label = Classification::positive;
        continue;
      }
      if(pos.empty() && (unclass.empty() || working_set.force(unclass, Classification::negative))) {
        leaf->label = Classification::negative;
        continue;
      }

      const Attribute *attribute = nullptr;
      double attribute_gain = 0;
      for(auto attr: rope::add(leaf->attributes.first, leaf->attributes.second)) {
        auto ig = gain(attr, pos, neg, unclass);
        if(!attribute || ig > attribute_gain || (ig == attribute_gain && attr->_level >= attribute->_level)) {
          attribute_gain = ig;
          attribute = attr;
          if(attribute_gain == 1) {
            break;
          }
        }
      }
      if(!attribute) {
        return std::nullopt;
      }

      leaf->attribute = attribute;
      leaf->attributes.first.remove(attribute);
      leaf->attributes.second.remove(attribute);
      leaf->left = std::make_unique<DTNode>();
      leaf->right = std::make_unique<DTNode>();
      leaf->left->attributes = leaf->attributes;
      leaf->right->attributes = std::move(leaf->attributes);
      for(auto point: leaf->points) {
        auto &child = attribute->satisfied_by(point) ? leaf->left : leaf->right;
        child->points.push_back(point);
      }
      leaves.push_back(leaf->left.get());
      leaves.push_back(leaf->right.get());
    }

    std::unordered_map<const Predicate *, termface::core::Expr> solution;
#ifndef NDEBUG
    std::cout << "Classifier.learn!" << "\n";
#endif
    auto &context = quantifier_manager().context();
    using Rule = termface::core::Simplification;
    for(const auto &[predicate, root]: roots) {
      // Remove true and false leaves before lifting and instantiating the tree.
      auto formula = context.simplify(root.to_formula(context), {Rule::neutral_elements, Rule::absorbing_elements,
                                                               Rule::associative_flatten});
      solution.emplace(predicate, formula);
#ifndef NDEBUG
      std::cout << "    -" << predicate->name() << ": " << context.to_string(formula) << "\n";
#endif
    }
    return solution;
  }

  double Classifier::gain(const Attribute *attribute, const Datapoints &pos, const Datapoints &neg,
                          const Datapoints &unclass) {
    // compute entropy
    double all_pos = 0;
    double all_neg = 0;
    double sat_pos = 0;
    double sat_neg = 0;
    double sat_unclass = 0;
    double unsat_pos = 0;
    double unsat_neg = 0;
    double unsat_unclass = 0;
    for(auto diagram: pos) {
      if(attribute->satisfied_by(diagram)) {
        sat_pos += 1;
      } else {
        unsat_pos += 1;
      }
      all_pos += 1;
    }
    for(auto diagram: neg) {
      if(attribute->satisfied_by(diagram)) {
        sat_neg += 1;
      } else {
        unsat_neg += 1;
      }
      all_neg += 1;
    }
    for(auto diagram: unclass) {
      if(attribute->satisfied_by(diagram)) {
        sat_unclass += 1;
      } else {
        unsat_unclass += 1;
      }
      all_neg += 1;
    }
    if((sat_pos == 0 && sat_neg == 0 && sat_unclass == 0) ||
       (unsat_pos == 0 && unsat_neg == 0 && unsat_unclass == 0)) {
      return 0;
    }
    // all entropy
    double all_H;
    if(all_pos == 0 || all_neg == 0) {
      all_H = 0;
    } else {
      auto np = all_pos + all_neg;
      auto pnp = all_pos / np;
      auto nnp = all_neg / np;
      all_H = -std::log2(pnp) * pnp - std::log2(nnp) * nnp;
    }
    // sat entropy
    double sat_H;
    if(sat_pos == 0 || sat_neg == 0) {
      sat_H = 0;
    } else {
      auto np = sat_pos + sat_neg;
      auto pnp = sat_pos / np;
      auto nnp = sat_neg / np;
      sat_H = -std::log2(pnp) * pnp - std::log2(nnp) * nnp;
    }
    // unsat entropy
    double unsat_H;
    if(unsat_pos == 0 || unsat_neg == 0) {
      unsat_H = 0;
    } else {
      auto np = unsat_pos + unsat_neg;
      auto pnp = unsat_pos / np;
      auto nnp = unsat_neg / np;
      unsat_H = -std::log2(pnp) * pnp - std::log2(nnp) * nnp;
    }
    // information gain
    double ig = all_H - (sat_pos + sat_neg) / (all_pos + all_neg) * sat_H -
                (unsat_pos + unsat_neg) / (all_pos + all_neg) * unsat_H;
    return ig;
  }

}
