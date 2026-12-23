//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <map>
#include <optional>
#include <set>
#include <unordered_map>
#include "tapis/problem.hh"
#include "tapis/engines/buckets.hh"
#include "tapis/engines/hornice/datapoint.hh"

namespace tapis::HornICE::qdt {

  namespace tf = termface::core;

  /// Rewrite a candidate over the current dimensions. Clause-local symbols
  /// without a representative cannot be evaluated on a diagram.
  std::optional<tf::Expr> project_term(const LearningView &view, const tf::Expr &term);

  //*-- Attribute
  class Attribute {
  public:
    Attribute(const Predicate *predicate, tf::Expr constraint, std::size_t order);

    //*- properties

    inline tf::Expr constraint() const {
      return _constraint;
    }

    inline const Predicate *predicate() const {
      return _predicate;
    }

    inline std::size_t order() const {
      return _order;
    }

    mutable unsigned long _level = 0;

    //*- methods

    bool satisfied_by(const Datapoint *diagram) const;

  private:
    const Predicate *_predicate;
    tf::Expr _constraint;
    std::size_t _order;

    mutable std::unordered_map<const Datapoint *, bool> _sat_cache;
  };

  //*-- AttributeManager
  class AttributeManager {
  public:
    //*- methods

    const Attribute *get_attribute(const Predicate *predicate, const tf::Expr &constraint);

  private:
    struct ConstraintLess {
      bool operator()(const tf::Expr &left, const tf::Expr &right) const;
    };

    std::map<const Predicate *, std::map<tf::Expr, Attribute, ConstraintLess>> _cache;
  };

  //*-- AttributeSynthesizer
  class AttributeSynthesizer {
  public:
    virtual ~AttributeSynthesizer();

    //*- properties

    inline AttributeManager &attribute_manager() {
      return _attr_manager;
    }

    inline tf::Context &context() const {
      return *_context;
    }

    //*- methods

    inline void set_context(tf::Context *context) {
      _context = context;
    }

    virtual void set_predicate(const std::set<const Predicate *> &predicates) = 0;

    virtual void setup(const LearningViews &views) = 0;

    virtual std::pair<std::set<const Attribute *>, std::set<const Attribute *>>
    attributes(const Predicate *predicate) const = 0;

    virtual bool generate_attributes() = 0;

  private:
    AttributeManager _attr_manager;
    tf::Context *_context = nullptr;
  };

}
