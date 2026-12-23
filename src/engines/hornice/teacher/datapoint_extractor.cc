//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/hornice/teacher/datapoint_extractor.hh"

#include <iostream>
#include <utility>
#include <vector>

namespace tapis::HornICE {

  namespace tf = termface::core;

  //*-- DatapointExtractor
  DatapointExtractor::DatapointExtractor(const Problem &problem, DatapointManager &datapoints)
      : _problem(problem), _datapoints(datapoints) {}

  const DatapointConstraint *DatapointExtractor::extract(const CHCClause &clause, const tf::Model &model) const {
    Datapoints antecedents;
    antecedents.reserve(clause.body.size());
    for(const auto &atom: clause.body) { antecedents.push_back(_extract(atom, model)); }
    auto consequent = clause.is_query() ? nullptr : _extract(clause.head, model);
#ifndef NDEBUG
    std::cout << "    - ";
    if(antecedents.empty()) { std::cout << "true"; }
    for(std::size_t i = 0; i < antecedents.size(); ++i) {
      if(i) { std::cout << ", "; }
      std::cout << antecedents[i]->hash();
    }
    std::cout << " => " << (consequent ? consequent->hash() : "false") << "\n";
#endif
    return _datapoints.get_implication(std::move(antecedents), consequent);
  }

  const Datapoint *DatapointExtractor::_extract(const tf::Expr &atom, const tf::Model &model) const {
    const auto &arguments = arguments_of(atom);
    std::vector<tf::Value> values;
    values.reserve(arguments.size());
    for(const auto &argument: arguments) { values.push_back(model->eval(argument)); }
    return _datapoints.get_concrete_datapoint(&_problem.predicate_of(atom), values);
  }

} // namespace tapis::HornICE
