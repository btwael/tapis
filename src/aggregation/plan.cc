//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/aggregation/plan.hh"

#include <stdexcept>
#include "tapis/problem.hh"

namespace tapis::aggregation {

  namespace {

    bool integer_array(const termface::core::Sort &sort) {
      if(auto sized = std::dynamic_pointer_cast<termface::core::SizedArraySort>(sort)) {
        return sized->element()->is_int();
      }
      auto native = std::dynamic_pointer_cast<termface::core::ArraySort>(sort);
      return native && native->index()->is_int() && native->element()->is_int();
    }

    [[noreturn]] void invalid_plan() {
      throw std::invalid_argument("Expected sum, count or a comma-separated selection such as sum[a,b],count[c] "
                                  "for --aggregation");
    }

  } // namespace

  //*-- Plan
  Plan Plan::parse(std::string_view text) {
    Plan result;
    while(true) {
      auto name = text.substr(0, text.find_first_of("[,"));
      if(name != "sum" && name != "count") { invalid_plan(); }
      auto [it, fresh] = result._arrays.try_emplace(name == "sum" ? Term::Kind::sum : Term::Kind::count);
      if(!fresh) { invalid_plan(); }
      text.remove_prefix(name.size());
      if(text.starts_with('[')) {
        text.remove_prefix(1);
        while(true) {
          auto end = text.find_first_of(",]");
          if(end == 0 || end == std::string_view::npos) { invalid_plan(); }
          auto array = text.substr(0, end);
          if(array.find_first_of("[ \t\r\n") != std::string_view::npos || !it->second.emplace(array).second) {
            invalid_plan();
          }
          bool last = text[end] == ']';
          text.remove_prefix(end + 1);
          if(last) { break; }
        }
      }
      if(text.empty()) { return result; }
      if(!text.starts_with(',')) { invalid_plan(); }
      text.remove_prefix(1);
    }
  }

  bool Plan::selects(Term::Kind kind, const std::string &array) const {
    auto it = _arrays.find(kind);
    return it != _arrays.end() && (it->second.empty() || it->second.contains(array));
  }

  void Plan::validate(const Problem &problem) const {
    std::set<std::string> missing;
    for(const auto &[kind, arrays]: _arrays) { missing.insert(arrays.begin(), arrays.end()); }
    if(missing.empty()) { return; }
    for(const auto &predicate: problem.predicates()) {
      for(std::size_t i = 0; i < predicate.parameters().size(); ++i) {
        if(integer_array(predicate.parameters()[i]->sort())) { missing.erase(predicate.parameter_info(i).name); }
      }
    }
    // A straight-line program can have only clause-local arrays. Its SSA
    // symbols still carry the source name followed by the version.
    for(const auto &assertion: problem.assertions()) {
      if(missing.empty()) { return; }
      if(!assertion.chc()) { continue; }
      for(const auto &variable: assertion.chc()->variables) {
        if(!integer_array(variable->sort())) { continue; }
        const auto &name = std::static_pointer_cast<termface::core::Constant>(variable)->name();
        missing.erase(name.substr(0, name.find('@')));
      }
    }
    if(!missing.empty()) {
      throw std::invalid_argument("Unknown integer array '" + *missing.begin() + "' for --aggregation");
    }
  }

} // namespace tapis::aggregation
