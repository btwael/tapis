//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "path.hh"

namespace hcvc::fe::c {

  //*-- Path
  Path::Path(Module &module)
      : _module(&module), _store(module.context()) {}

  std::vector<Expr> Path::arguments(const Predicate *predicate) const {
    std::vector<Expr> result;
    result.reserve(predicate->parameters().size());
    for(auto variable: predicate->parameters()) {
      result.push_back(_store.value(variable));
    }
    return result;
  }

  void Path::assume(const Expr &condition) {
    _constraints.push_back(condition);
  }

  void Path::assume(Predicate *predicate) {
    assume(predicate, arguments(predicate));
  }

  void Path::assume(Predicate *predicate, const std::vector<Expr> &arguments) {
    _predicates.push_back(std::make_shared<PredicateApplication>(predicate, arguments, _module->context()));
  }

  void Path::emit(Predicate *predicate) const {
    emit(predicate, arguments(predicate));
  }

  void Path::emit(Predicate *predicate, const std::vector<Expr> &arguments) const {
    auto head = std::make_shared<PredicateApplication>(predicate, arguments, _module->context());
    _module->hypergraph().add(new Clause(_predicates, _constraints, head, _module->context()));
  }

  void Path::assure(const Expr &condition, Weakness weakness) const {
    auto constraints = _constraints;
    constraints.push_back(!condition);
    auto clause = new Clause(_predicates, std::move(constraints), std::nullopt, _module->context());
    _module->hypergraph().add(clause, weakness);
  }

  void Path::start_at(InvariantPredicate *invariant) {
    _store.reset_versions();
    _predicates.clear();
    _constraints.clear();
    assume(invariant);
  }

}
