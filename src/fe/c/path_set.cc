//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "path_set.hh"

#include <iterator>

namespace tapis::fe::c {

  //*-- PathSet
  PathSet::PathSet(Path path) { add(std::move(path)); }

  void PathSet::add(Path path) { _paths.push_back(std::move(path)); }

  void PathSet::extend(PathSet other) {
    _paths.insert(_paths.end(), std::make_move_iterator(other.begin()), std::make_move_iterator(other.end()));
  }

  void PathSet::enter_scope() {
    for(auto &path: _paths) path.store().enter_scope();
  }

  void PathSet::leave_scope() {
    for(auto &path: _paths) path.store().leave_scope();
  }

  void PathSet::emit(Signature *predicate) const {
    for(const auto &path: _paths) path.emit(predicate);
  }

} // namespace tapis::fe::c
