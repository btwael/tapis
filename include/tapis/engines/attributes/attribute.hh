//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <optional>
#include <unordered_map>
#include "hcvc/context.hh"
#include "hcvc/logic/term.hh"
#include "tapis/engines/buckets.hh"
#include "tapis/engines/hornice/datapoint.hh"

namespace tapis::HornICE::qdt {

  /// Rewrite a candidate over the current dimensions. Clause-local symbols
  /// without a representative cannot be evaluated on a diagram.
  std::optional<hcvc::Expr> project_term(const LearningView &view, const hcvc::Expr &term);

  //*-- Attribute
  class Attribute {
  public:
    Attribute(const hcvc::Predicate *predicate, hcvc::Expr constraint, std::size_t order);

    //*- properties

    inline hcvc::Expr constraint() const {
      return _constraint;
    }

    inline const hcvc::Predicate *predicate() const {
      return _predicate;
    }

    inline std::size_t order() const {
      return _order;
    }

    mutable unsigned long _level = 0;

    //*- methods

    bool satisfied_by(const Datapoint *diagram) const;

  private:
    const hcvc::Predicate *_predicate;
    hcvc::Expr _constraint;
    std::size_t _order;

    mutable std::unordered_map<const Datapoint *, bool> _sat_cache;
  };

  //*-- AttributeManager
  class AttributeManager {
  public:
    //*- methods

    const Attribute *get_attribute(const hcvc::Predicate *predicate, const hcvc::Expr &constraint);

  private:
    std::map<const hcvc::Predicate *, std::map<std::string, Attribute>> _cache;
  };

  //*-- AttributeSynthesizer
  class AttributeSynthesizer {
  public:
    virtual ~AttributeSynthesizer();

    //*- properties

    inline AttributeManager &attribute_manager() {
      return _attr_manager;
    }

    inline hcvc::Context &context() const {
      return *_context;
    }

    //*- methods

    inline void set_context(hcvc::Context *context) {
      _context = context;
    }

    virtual void set_predicate(const std::set<const hcvc::Predicate *> &predicates) = 0;

    virtual void setup(const LearningViews &views) = 0;

    virtual std::pair<std::set<const Attribute *>, std::set<const Attribute *>>
    attributes(const hcvc::Predicate *predicate) const = 0;

    virtual bool generate_attributes() = 0;

  private:
    AttributeManager _attr_manager;
    hcvc::Context *_context = nullptr;
  };

}
