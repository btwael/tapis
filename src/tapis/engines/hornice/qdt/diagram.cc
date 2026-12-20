//
// Copyright (c) 2022 Wael-Amine Boutglay
//

#include "tapis/engines/hornice/qdt/diagram.hh"

#include <map>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>
#include "hcvc/program/variable.hh"

namespace tapis::HornICE::qdt {

  //*-- Diagramization
  Diagramization::Diagramization(QuantifierManager &quantifier_manager, z3::context &context)
      : _quantifier_manager(quantifier_manager),
        _manager(context) {}

  const Datapoints &Diagramization::get_diagrams(const Datapoint *source) {
    if(auto it = _cache.find(source); it != _cache.end()) {
      return it->second;
    }

    DatapointValues values;
    for(const auto &[variable, value]: source->values()) {
      if(!variable->type()->is_array()) {
        values.emplace(variable, value);
      }
    }

    const auto &quantifiers = _quantifier_manager.quantifiers(source->predicate());
    std::vector<const hcvc::ArrayLiteral *> arrays;
    for(auto qi: quantifiers) {
      auto array = dynamic_cast<const hcvc::ArrayLiteral *>(source->values().at(qi->array).get());
      if(!array) {
        throw std::invalid_argument("Diagramization requires concrete array values");
      }
      if(array->values().empty()) {
        return _cache[source];
      }
      arrays.push_back(array);
    }

    // Refinement may interleave quantifiers from different arrays. Keep an
    // independent lower bound for each array while enumerating assignments.
    Datapoints diagrams;
    std::map<const hcvc::Variable *, std::size_t> lower_bounds;
    auto enumerate = [&](auto &self, std::size_t depth) -> void {
      if(depth == quantifiers.size()) {
        diagrams.push_back(_manager.get_datapoint(source->predicate(), values));
        return;
      }

      auto qi = quantifiers[depth];
      const auto &elements = arrays[depth]->values();
      auto &lower = lower_bounds[qi->array];
      const auto first = lower;
      for(std::size_t index = first; index < elements.size(); ++index) {
        lower = index;
        values[qi->quantifier] = hcvc::IntegerLiteral::get(std::to_string(index), qi->quantifier->type(),
                                                           _quantifier_manager.context());
        values[qi->accessor] = elements[index];
        self(self, depth + 1);
      }
      lower = first;
    };
    enumerate(enumerate, 0);
    return _cache.emplace(source, std::move(diagrams)).first->second;
  }

  const DatapointConstraint *Diagramization::reduce(const DatapointConstraint *constraint) {
    auto formula = constraint->formula();
    auto &context = formula.ctx();
    z3::expr_vector from(context), to(context);
    Datapoints projected;
    std::unordered_set<const Datapoint *> seen;
    for(auto source: constraint->datapoints()) {
      z3::expr_vector terms(context);
      for(auto diagram: get_diagrams(source)) {
        terms.push_back(diagram->constant());
        if(seen.insert(diagram).second) {
          projected.push_back(diagram);
        }
      }
      from.push_back(source->constant());
      if(terms.empty()) {
        to.push_back(context.bool_val(true));
      } else {
        to.push_back(terms.size() == 1 ? terms[0] : z3::mk_and(terms));
      }
    }
    return _manager.get_constraint(std::move(projected), formula.substitute(from, to));
  }

  void Diagramization::clear() {
    _cache.clear();
    _manager.clear();
  }

}
