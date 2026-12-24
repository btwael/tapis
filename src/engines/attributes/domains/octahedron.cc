//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/attributes/domains/octahedron.hh"

namespace tapis::HornICE::qdt {

  //*-- OctahedronEnumerator
  Enumerator::Terms OctahedronEnumerator::build_bases() const {
    Terms bases;
    auto add_pair = [&](const tf::Expr &first, const tf::Expr &second) {
      for(const auto &x: {first, context().neg(first)}) {
        for(const auto &y: {second, context().neg(second)}) { bases.push_back(context().add(x, y)); }
      }
    };
    auto add_triple = [&](const tf::Expr &first, const tf::Expr &second, const tf::Expr &third) {
      for(const auto &x: {first, context().neg(first)}) {
        for(const auto &y: {second, context().neg(second)}) {
          for(const auto &z: {third, context().neg(third)}) { bases.push_back(context().add({x, y, z})); }
        }
      }
    };

    // Emit each triple's signed pairs before its signed sums.
    const auto &variables = terms();
    for(std::size_t i = 0; i + 2 < variables.size(); ++i) {
      for(std::size_t j = i + 1; j + 1 < variables.size(); ++j) {
        for(std::size_t k = j + 1; k < variables.size(); ++k) {
          add_pair(variables[i], variables[j]);
          add_pair(variables[i], variables[k]);
          add_pair(variables[j], variables[k]);
          add_triple(variables[i], variables[j], variables[k]);
        }
      }
    }
    return bases;
  }

} // namespace tapis::HornICE::qdt
