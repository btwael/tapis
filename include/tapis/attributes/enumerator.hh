//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <memory>
#include <vector>
#include "tapis/options.hh"
#include "attribute_manager.hh"

namespace tapis::attributes {

  //*-- Enumerator
  class Enumerator {
  public:
    using Terms = std::vector<tf::Expr>;

    Enumerator(const Predicate *predicate, const Terms &terms, AttributeManager &manager, tf::Context &context);

    virtual ~Enumerator() = default;

    //*- properties

    inline tf::Context &context() const { return _context; }

    virtual bool has_terminated() const { return false; }

    inline const Predicate *predicate() const { return _predicate; }

    inline const Terms &terms() const { return _terms; }

    //*- methods

    /// After seeding, return a test from this domain that splits the group,
    /// or nullptr if the domain cannot distinguish its points.
    virtual tf::Expr separator(const ice::Datapoints &group) const { return nullptr; }

    virtual void enumerate() = 0;

  protected:
    inline void emit(const tf::Expr &test) { _manager.get_attribute(_predicate, test); }

    /// The order of pairs is also the tie-breaking order for equal gains.
    template<typename Visitor>
    void for_each_pair(Visitor visit) const {
      for(std::size_t i = 0; i + 1 < _terms.size(); ++i) {
        for(std::size_t j = i + 1; j < _terms.size(); ++j) { visit(_terms[i], _terms[j]); }
      }
    }

  private:
    tf::Context &_context;
    const Predicate *_predicate;
    AttributeManager &_manager;
    Terms _terms;
  };

  //*-- FiniteEnumerator
  /// Boolean, relational and pattern tests are exhausted in a single batch.
  class FiniteEnumerator: public Enumerator {
  public:
    using Enumerator::Enumerator;

    //*- properties

    bool has_terminated() const final { return _done; }

    //*- methods

    void enumerate() final;

  private:
    bool _done = false;

    //*- methods

    virtual void generate() = 0;
  };

  //*-- create_enumerator
  std::unique_ptr<Enumerator> create_enumerator(AttributeDomain domain, const Predicate *predicate,
                                                const Enumerator::Terms &terms, AttributeManager &manager,
                                                tf::Context &context);

} // namespace tapis::attributes
