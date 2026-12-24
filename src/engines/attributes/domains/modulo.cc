//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/attributes/domains/modulo.hh"

#include <algorithm>
#include <limits>
#include <string>

namespace tapis::HornICE::qdt {

  namespace {

    unsigned long long magnitude(const tf::Value &value) {
      // The unsigned magnitude also represents the most negative signed integer.
      auto text = std::static_pointer_cast<tf::IntValue>(value)->value();
      return std::stoull(text.front() == '-' ? text.substr(1) : text);
    }

  } // namespace

  //*-- Kmod0Enumerator
  tf::Expr Kmod0Enumerator::separator(const Datapoints &group) const {
    if(group.size() < 2) { return nullptr; }
    for(const auto &term: terms()) {
      auto first = magnitude(evaluate_term(term, group.front()));
      for(std::size_t i = 1; i < group.size(); ++i) {
        auto next = magnitude(evaluate_term(term, group[i]));
        if(first == next) { continue; }
        // The larger magnitude divides itself but not the smaller nonzero
        // value. Zero is divisible by everything, so choose a non-divisor.
        auto divisor = std::max(first, next);
        if(first == 0 || next == 0) {
          auto nonzero = divisor;
          divisor = 2;
          while(nonzero % divisor == 0) { ++divisor; }
        }
        auto text = divisor > std::numeric_limits<long long>::max()
                            ? std::to_string(std::numeric_limits<long long>::min())
                            : std::to_string(divisor);
        auto remainder = context().mod(term, context().Int.value(text)->expr());
        return context().eq(remainder, context().Int.value("0")->expr());
      }
    }
    return nullptr;
  }

  void Kmod0Enumerator::enumerate() {
    auto k = ++_bound;
    auto zero = context().Int.value("0")->expr();
    auto divisor = context().Int.value(std::to_string(k))->expr();
    for(const auto &term: terms()) {
      auto f = context().eq(context().mod(term, divisor), zero);
      emit(f);
    }
  }

} // namespace tapis::HornICE::qdt
