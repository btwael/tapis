//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "path.hh"

namespace tapis::fe::c {

  //*-- PathSet
  /// Alternatives that can reach the same program point.
  class PathSet {
  public:
    PathSet() = default;

    explicit PathSet(Path path);

    //*- properties

    bool empty() const {
      return _paths.empty();
    }

    Path &front() {
      return _paths.front();
    }

    auto begin() {
      return _paths.begin();
    }

    auto end() {
      return _paths.end();
    }

    //*- methods

    void add(Path path);

    void extend(PathSet other);

    void enter_scope();

    void leave_scope();

    void emit(Signature *predicate) const;

  private:
    std::vector<Path> _paths;
  };

}
