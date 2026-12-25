//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/quantification_plan.hh"

#include <stdexcept>

namespace tapis {

  namespace {

    [[noreturn]] void invalid_prefix() {
      throw std::invalid_argument("Expected none or forall/exists blocks separated by '.' and optionally two prefixes "
                                  "joined by '&' or '|' for --quantification");
    }

    QuantifierSpec block(std::string_view text) {
      auto start = text.find('[');
      auto name = text.substr(0, start);
      using Kind = termface::core::Quantifier;
      if(name != "forall" && name != "exists") { invalid_prefix(); }
      QuantifierSpec result{name == "forall" ? Kind::forall : Kind::exists, {}};
      if(start == std::string_view::npos) { return result; }
      if(!text.ends_with(']')) { invalid_prefix(); }
      text = text.substr(start + 1, text.size() - start - 2);
      while(true) {
        auto end = text.find(',');
        auto array = text.substr(0, end);
        if(array.empty() || array.find_first_of("[] \t\r\n") != std::string_view::npos ||
           !result.arrays.emplace(array).second) {
          invalid_prefix();
        }
        if(end == std::string_view::npos) { return result; }
        text.remove_prefix(end + 1);
      }
    }

    QuantificationPlan::Prefix prefix(std::string_view text) {
      if(text == "none") { return {}; }
      QuantificationPlan::Prefix result;
      while(true) {
        auto end = text.find('.');
        result.push_back(block(text.substr(0, end)));
        if(end == std::string_view::npos) { return result; }
        text.remove_prefix(end + 1);
      }
    }

  } // namespace

  //*-- QuantificationPlan
  QuantificationPlan QuantificationPlan::parse(std::string_view text) {
    auto split = text.find_first_of("&|");
    if(split == std::string_view::npos) { return {prefix(text), {}, Connective::none}; }
    auto op = text[split] == '&' ? Connective::conjunction : Connective::disjunction;
    if(text.find_first_of("&|", split + 1) != std::string_view::npos) { invalid_prefix(); }
    return {prefix(text.substr(0, split)), prefix(text.substr(split + 1)), op};
  }

} // namespace tapis
