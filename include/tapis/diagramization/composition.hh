//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <map>
#include <utility>
#include "tapis/diagramization/pass.hh"

namespace tapis::diagramization {

  //*-- Composition
  /// A split introduces two independent classifications in the same ICE sample.
  /// Only this pass knows the connective used to recover the source predicate.
  class Composition: public Pass {
  public:
    using Branches = std::pair<Predicate, Predicate>;

    //*- methods

    const Branches &split(const Predicate *predicate);

    void transform(Problem &problem) override;

    z3::expr project(const ice::Datapoint *source, const Predicate *predicate, const ice::DatapointValues &values,
                     const Next &next) const override;

    void lift(ice::Hypothesis &hypothesis) const override;

  protected:
    enum class Connective { conjunction, disjunction };

    explicit Composition(Connective connective) : _connective(connective) {}

  private:
    Connective _connective;
    std::map<const Predicate *, Branches> _branches;
  };

  //*-- Conjoin
  class Conjoin final: public Composition {
  public:
    Conjoin() : Composition(Connective::conjunction) {}
  };

  //*-- Disjoin
  class Disjoin final: public Composition {
  public:
    Disjoin() : Composition(Connective::disjunction) {}
  };

} // namespace tapis::diagramization
