//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <map>
#include <set>
#include <string>
#include <string_view>
#include "tapis/aggregation/term.hh"

namespace tapis {
  class Problem;
}

namespace tapis::aggregation {

  //*-- Plan
  /// Each enabled operator selects all integer arrays or a named subset.
  class Plan {
  public:
    static Plan parse(std::string_view text);

    //*- properties

    inline bool empty() const { return _arrays.empty(); }

    bool selects(Term::Kind kind, const std::string &array) const;

    //*- methods

    void validate(const Problem &problem) const;

  private:
    std::map<Term::Kind, std::set<std::string>> _arrays;
  };

} // namespace tapis::aggregation
