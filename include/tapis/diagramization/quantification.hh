//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <optional>
#include <set>
#include "tapis/diagramization/pass.hh"
#include "tapis/quantifier.hh"

namespace tapis::diagramization {

  //*-- Quantification
  /// Each stage enumerates one block. The following stages see the current
  /// assignment and return one Boolean formula for it.
  class Quantification: public Pass {
  public:
    Quantification(QuantifierManager &manager, std::size_t depth, bool quantify = true)
        : _manager(manager), _depth(depth), _quantify(quantify) {}

    //*- methods

    void use_right_prefix(const Predicate *predicate);

    void transform(Problem &problem) override;

    z3::expr project(const ice::Datapoint *source, const Predicate *predicate, const ice::DatapointValues &values,
                     const Next &next) const override;

    void lift(ice::Hypothesis &hypothesis) const override;

    bool refine(const ice::DatapointSet &sample) override;

  protected:
    Quantification(QuantifierManager &manager, termface::core::Quantifier kind, bool quantify)
        : _manager(manager), _depth(0), _quantify(quantify), _kind(kind) {}

  private:
    std::map<const Predicate *, const Predicate *> _sources;
    std::set<const Predicate *> _right;
    QuantifierManager &_manager;
    std::size_t _depth;
    bool _quantify;
    std::optional<termface::core::Quantifier> _kind;

    //*- methods

    const QuantifierBlock *block(const Predicate *predicate) const;
  };

} // namespace tapis::diagramization
