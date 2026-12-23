//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <list>
#include <memory>
#include "tapis/options.hh"
#include "attribute.hh"

namespace tapis::HornICE::qdt {

  //*-- Enumerator
  class Enumerator {
  public:
    Enumerator(const Predicate *predicate, const std::vector<tf::Expr> &terms,
               AttributeManager &attribute_manager,
               tf::Context &context);

    virtual ~Enumerator();

    //*- properties

    inline const std::set<const Attribute *> &attributes() const {
      return _attributes;
    }

    inline AttributeManager &attribute_manager() {
      return _attribute_manager;
    }

    inline tf::Context &context() {
      return _context;
    }

    virtual bool has_terminated() const = 0;

    virtual bool is_finite() const = 0;

    virtual bool is_incremental() const = 0;

    inline const Predicate *predicate() const {
      return _predicate;
    }

    inline const std::vector<tf::Expr> &terms() const {
      return _terms;
    }

    //*- methods

    virtual void enumerate() = 0;

  private:
    tf::Context &_context;
    const Predicate *_predicate;
    AttributeManager &_attribute_manager;
    std::vector<tf::Expr> _terms;

  protected:
    void enumerate_bounds(const std::list<tf::Expr> &bases, long bound);

    std::set<const Attribute *> _attributes;
  };

  //*-- EmptyEnumerator
  class EmptyEnumerator: public Enumerator {
  public:
    EmptyEnumerator(const Predicate *predicate, const std::vector<tf::Expr> &terms,
                    AttributeManager &attribute_manager, tf::Context &context);

    ~EmptyEnumerator() override;

    //*- properties

    bool has_terminated() const override;

    bool is_finite() const override;

    bool is_incremental() const override;

    //*- methods

    void enumerate() override;
  };

  //*-- BooleanEnumerator
  class BooleanEnumerator: public Enumerator {
  public:
    BooleanEnumerator(const Predicate *predicate, const std::vector<tf::Expr> &terms,
                      AttributeManager &attribute_manager, tf::Context &context);

    ~BooleanEnumerator() override;

    //*- properties

    bool has_terminated() const override;

    bool is_finite() const override;

    bool is_incremental() const override;

    //*- methods

    void enumerate() override;

  private:
    bool _has_terminated;
  };

  //*-- EqualityEnumerator
  class EqualityEnumerator: public Enumerator {
  public:
    EqualityEnumerator(const Predicate *predicate, const std::vector<tf::Expr> &terms,
                       AttributeManager &attribute_manager, tf::Context &context);

    ~EqualityEnumerator() override;

    //*- properties

    bool has_terminated() const override;

    bool is_finite() const override;

    bool is_incremental() const override;

    //*- methods

    void enumerate() override;

  private:
    bool _has_terminated;
  };

  //*-- UpperBoundEnumerator
  class UpperBoundEnumerator: public Enumerator {
  public:
    UpperBoundEnumerator(const Predicate *predicate, const std::vector<tf::Expr> &terms,
                         AttributeManager &attribute_manager, tf::Context &context);

    ~UpperBoundEnumerator() override;

    //*- properties

    bool has_terminated() const override;

    bool is_finite() const override;

    bool is_incremental() const override;

    //*- methods

    void enumerate() override;

  private:
    bool _has_terminated;
  };

  //*-- StrictUpperBoundEnumerator
  class StrictUpperBoundEnumerator: public Enumerator {
  public:
    StrictUpperBoundEnumerator(const Predicate *predicate, const std::vector<tf::Expr> &terms,
                               AttributeManager &attribute_manager, tf::Context &context);

    ~StrictUpperBoundEnumerator() override;

    //*- properties

    bool has_terminated() const override;

    bool is_finite() const override;

    bool is_incremental() const override;

    //*- methods

    void enumerate() override;

  private:
    bool _has_terminated;
  };

  //*-- IntervalEnumerator
  class IntervalEnumerator: public Enumerator {
  public:
    IntervalEnumerator(const Predicate *predicate, const std::vector<tf::Expr> &terms,
                       AttributeManager &attribute_manager, tf::Context &context);

    ~IntervalEnumerator() override;

    //*- properties

    bool has_terminated() const override;

    bool is_finite() const override;

    bool is_incremental() const override;

    //*- methods

    void enumerate() override;

  private:
    bool _has_started;
    long _bound;
    std::list<tf::Expr> _bases;
  };

  //*-- DifferenceBoundEnumerator
  class DifferenceBoundEnumerator: public Enumerator {
  public:
    DifferenceBoundEnumerator(const Predicate *predicate, const std::vector<tf::Expr> &terms,
                              AttributeManager &attribute_manager, tf::Context &context);

    ~DifferenceBoundEnumerator() override;

    //*- properties

    bool has_terminated() const override;

    bool is_finite() const override;

    bool is_incremental() const override;

    //*- methods

    void enumerate() override;

  private:
    bool _has_started;
    long _bound;
    std::list<tf::Expr> _bases;
  };

  //*-- OctagonEnumerator
  class OctagonEnumerator: public Enumerator {
  public:
    OctagonEnumerator(const Predicate *predicate, const std::vector<tf::Expr> &terms,
                      AttributeManager &attribute_manager, tf::Context &context, bool same_sign_only = false);

    ~OctagonEnumerator() override;

    //*- properties

    bool has_terminated() const override;

    bool is_finite() const override;

    bool is_incremental() const override;

    //*- methods

    void enumerate() override;

  private:
    bool _same_sign_only;
    bool _has_started;
    long _bound;
    std::list<tf::Expr> _bases;
  };

  //*-- OctahedronEnumerator
  class OctahedronEnumerator: public Enumerator {
  public:
    OctahedronEnumerator(const Predicate *predicate, const std::vector<tf::Expr> &terms,
                         AttributeManager &attribute_manager, tf::Context &context);

    ~OctahedronEnumerator() override;

    //*- properties

    bool has_terminated() const override;

    bool is_finite() const override;

    bool is_incremental() const override;

    //*- methods

    void enumerate() override;

  private:
    bool _has_started;
    long _bound;
    std::list<tf::Expr> _bases;
  };

  //*-- PolyhedraEnumerator
  class PolyhedraEnumerator: public Enumerator {
  public:
    PolyhedraEnumerator(const Predicate *predicate, const std::vector<tf::Expr> &terms,
                        AttributeManager &attribute_manager, tf::Context &context);

    ~PolyhedraEnumerator() override;

    //*- properties

    bool has_terminated() const override;

    bool is_finite() const override;

    bool is_incremental() const override;

    //*- methods

    void enumerate() override;

  private:
    long _bound;
  };

  //*-- Kmod0Enumerator
  class Kmod0Enumerator: public Enumerator {
  public:
    Kmod0Enumerator(const Predicate *predicate, const std::vector<tf::Expr> &terms,
                    AttributeManager &attribute_manager, tf::Context &context);

    ~Kmod0Enumerator() override;

    //*- properties

    bool has_terminated() const override;

    bool is_finite() const override;

    bool is_incremental() const override;

    //*- methods

    void enumerate() override;

  private:
    long _bound;
  };

  //*-- create_enumerator
  Enumerator *create_enumerator(AttributeDomain domain, const Predicate *predicate,
                                const std::vector<tf::Expr> &terms,
                                AttributeManager &attribute_manager, tf::Context &context);

  //*-- EnumerationTerms
  /// Numeric domains enumerate within each bucket. Program patterns can
  /// explicitly relate terms from different buckets, e.g. a[k] == k.
  class EnumerationTerms {
  public:
    using Terms = std::vector<tf::Expr>;
    using Enumerators = std::vector<std::unique_ptr<Enumerator>>;

    EnumerationTerms(const LearningView &view, tf::Context &context, Terms indices = {});

    //*- properties

    inline const Terms &indices() const {
      return _indices;
    }

    inline const Terms &data() const {
      return _data;
    }

    //*- methods

    void create_enumerators(const Predicate *predicate, AttributeManager &manager, tf::Context &context,
                            Enumerators &index_enumerators, Enumerators &data_enumerators) const;

  private:
    Terms _indices, _data, _booleans, _quantifiers;
    std::map<BucketId, Terms> _buckets;
  };

}
