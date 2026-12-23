//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/attributes/enumerator.hh"

#include <utility>

namespace tapis::HornICE::qdt {

  //*-- Enumerator
  Enumerator::Enumerator(const Predicate *predicate, const std::vector<tf::Expr> &terms,
                         AttributeManager &attribute_manager, tf::Context &context)
      : _context(context),
        _predicate(predicate),
        _attribute_manager(attribute_manager),
        _terms(terms) {}

  Enumerator::~Enumerator() = default;

  void Enumerator::enumerate_bounds(const std::list<tf::Expr> &bases, long bound) {
    auto upper = context().Int.value(std::to_string(bound))->expr();
    auto lower = context().Int.value(std::to_string(-bound))->expr();
    for(const auto &base: bases) {
      if(bound != 0) {
        _attributes.insert(attribute_manager().get_attribute(predicate(), context().le(base, lower)));
      }
      _attributes.insert(attribute_manager().get_attribute(predicate(), context().le(base, upper)));
    }
  }

  //*-- EmptyEnumerator
  EmptyEnumerator::EmptyEnumerator(const Predicate *predicate,
                                   const std::vector<tf::Expr> &terms,
                                   AttributeManager &attribute_manager, tf::Context &context)
      : Enumerator(predicate, terms, attribute_manager, context) {}

  EmptyEnumerator::~EmptyEnumerator() = default;

  bool EmptyEnumerator::has_terminated() const {
    return true;
  }

  bool EmptyEnumerator::is_finite() const {
    return true;
  }

  bool EmptyEnumerator::is_incremental() const {
    return false;
  }

  void EmptyEnumerator::enumerate() {}

  //*-- BooleanEnumerator
  BooleanEnumerator::BooleanEnumerator(const Predicate *predicate,
                                       const std::vector<tf::Expr> &terms,
                                       AttributeManager &attribute_manager, tf::Context &context)
      : Enumerator(predicate, terms, attribute_manager, context),
        _has_terminated(false) {
    // assumes that all variables are of boolean sort.
  }

  BooleanEnumerator::~BooleanEnumerator() = default;

  bool BooleanEnumerator::has_terminated() const {
    return _has_terminated;
  }

  bool BooleanEnumerator::is_finite() const {
    return true;
  }

  bool BooleanEnumerator::is_incremental() const {
    return false;
  }

  void BooleanEnumerator::enumerate() {
    _has_terminated = true;
    for(const auto &symbol: terms()) {
      auto attribute = attribute_manager().get_attribute(predicate(), symbol);
      _attributes.insert(attribute);
    }
  }

  //*-- EqualityEnumerator
  EqualityEnumerator::EqualityEnumerator(const Predicate *predicate,
                                         const std::vector<tf::Expr> &terms,
                                         AttributeManager &attribute_manager,
                                         tf::Context &context)
      : Enumerator(predicate, terms, attribute_manager, context),
        _has_terminated(false) {}

  EqualityEnumerator::~EqualityEnumerator() = default;

  bool EqualityEnumerator::has_terminated() const {
    return _has_terminated;
  }

  bool EqualityEnumerator::is_finite() const {
    return true;
  }

  bool EqualityEnumerator::is_incremental() const {
    return false;
  }

  void EqualityEnumerator::enumerate() {
    _has_terminated = true;
    for(std::size_t i = 0; i + 1 < terms().size(); ++i) {
      const auto &symboli = terms()[i];
      for(std::size_t j = i + 1; j < terms().size(); ++j) {
        const auto &symbolj = terms()[j];
        auto attribute = attribute_manager().get_attribute(predicate(), context().eq(symboli, symbolj));
        _attributes.insert(attribute);
      }
    }
  }

  //*-- UpperBoundEnumerator
  UpperBoundEnumerator::UpperBoundEnumerator(const Predicate *predicate,
                                             const std::vector<tf::Expr> &terms,
                                             AttributeManager &attribute_manager,
                                             tf::Context &context)
      : Enumerator(predicate, terms, attribute_manager, context),
        _has_terminated(false) {}

  UpperBoundEnumerator::~UpperBoundEnumerator() = default;

  bool UpperBoundEnumerator::has_terminated() const {
    return _has_terminated;
  }

  bool UpperBoundEnumerator::is_finite() const {
    return true;
  }

  bool UpperBoundEnumerator::is_incremental() const {
    return false;
  }

  void UpperBoundEnumerator::enumerate() {
    _has_terminated = true;
    for(std::size_t i = 0; i + 1 < terms().size(); ++i) {
      const auto &symboli = terms()[i];
      for(std::size_t j = i + 1; j < terms().size(); ++j) {
        const auto &symbolj = terms()[j];
        auto attribute1 = attribute_manager().get_attribute(predicate(), context().le(symboli, symbolj));
        auto attribute2 = attribute_manager().get_attribute(predicate(), context().le(symbolj, symboli));
        _attributes.insert(attribute1);
        _attributes.insert(attribute2);
      }
    }
  }

  //*-- StrictUpperBoundEnumerator
  StrictUpperBoundEnumerator::StrictUpperBoundEnumerator(const Predicate *predicate,
                                                         const std::vector<tf::Expr> &terms,
                                                         AttributeManager &attribute_manager,
                                                         tf::Context &context)
      : Enumerator(predicate, terms, attribute_manager, context),
        _has_terminated(false) {}

  StrictUpperBoundEnumerator::~StrictUpperBoundEnumerator() = default;

  bool StrictUpperBoundEnumerator::has_terminated() const {
    return _has_terminated;
  }

  bool StrictUpperBoundEnumerator::is_finite() const {
    return true;
  }

  bool StrictUpperBoundEnumerator::is_incremental() const {
    return false;
  }

  void StrictUpperBoundEnumerator::enumerate() {
    _has_terminated = true;
    for(std::size_t i = 0; i + 1 < terms().size(); ++i) {
      const auto &symboli = terms()[i];
      for(std::size_t j = i + 1; j < terms().size(); ++j) {
        const auto &symbolj = terms()[j];
        auto attribute1 = attribute_manager().get_attribute(predicate(), context().lt(symboli, symbolj));
        auto attribute2 = attribute_manager().get_attribute(predicate(), context().lt(symbolj, symboli));
        _attributes.insert(attribute1);
        _attributes.insert(attribute2);
      }
    }
  }

  //*-- IntervalEnumerator
  IntervalEnumerator::IntervalEnumerator(const Predicate *predicate,
                                         const std::vector<tf::Expr> &terms,
                                         AttributeManager &attribute_manager,
                                         tf::Context &context)
      : Enumerator(predicate, terms, attribute_manager, context),
        _has_started(false),
        _bound(0) {}

  IntervalEnumerator::~IntervalEnumerator() = default;

  bool IntervalEnumerator::has_terminated() const {
    return false;
  }

  bool IntervalEnumerator::is_finite() const {
    return false;
  }

  bool IntervalEnumerator::is_incremental() const {
    return true;
  }

  void IntervalEnumerator::enumerate() {
    if(!_has_started) {
      _has_started = true;
      for(const auto &symbol: terms()) {
        _bases.push_back(symbol);
        _bases.push_back(context().neg(symbol));
      }
    }
    enumerate_bounds(_bases, _bound++);
  }

  //*-- DifferenceBoundEnumerator
  DifferenceBoundEnumerator::DifferenceBoundEnumerator(const Predicate *predicate,
                                                       const std::vector<tf::Expr> &terms,
                                                       AttributeManager &attribute_manager,
                                                       tf::Context &context)
      : Enumerator(predicate, terms, attribute_manager, context),
        _has_started(false),
        _bound(0) {}

  DifferenceBoundEnumerator::~DifferenceBoundEnumerator() = default;

  bool DifferenceBoundEnumerator::has_terminated() const {
    return false;
  }

  bool DifferenceBoundEnumerator::is_finite() const {
    return false;
  }

  bool DifferenceBoundEnumerator::is_incremental() const {
    return true;
  }

  void DifferenceBoundEnumerator::enumerate() {
    if(!_has_started) {
      _has_started = true;
      for(std::size_t i = 0; i + 1 < terms().size(); ++i) {
        const auto &symboli = terms()[i];
        for(std::size_t j = i + 1; j < terms().size(); ++j) {
          const auto &symbolj = terms()[j];
          _bases.push_back(context().sub(symboli, symbolj));
          _bases.push_back(context().sub(symbolj, symboli));
        }
      }
    }
    enumerate_bounds(_bases, _bound++);
  }

  //*-- OctagonEnumerator
  OctagonEnumerator::OctagonEnumerator(const Predicate *predicate,
                                       const std::vector<tf::Expr> &terms,
                                       AttributeManager &attribute_manager,
                                       tf::Context &context, bool same_sign_only)
      : Enumerator(predicate, terms, attribute_manager, context),
        _same_sign_only(same_sign_only),
        _has_started(false),
        _bound(0) {}

  OctagonEnumerator::~OctagonEnumerator() = default;

  bool OctagonEnumerator::has_terminated() const {
    return false;
  }

  bool OctagonEnumerator::is_finite() const {
    return false;
  }

  bool OctagonEnumerator::is_incremental() const {
    return true;
  }

  void OctagonEnumerator::enumerate() {
    if(!_has_started) {
      _has_started = true;
      for(std::size_t i = 0; i + 1 < terms().size(); ++i) {
        const auto &symboli = terms()[i];
        for(std::size_t j = i + 1; j < terms().size(); ++j) {
          const auto &symbolj = terms()[j];
          auto negative_i = context().neg(symboli);
          auto negative_j = context().neg(symbolj);
          _bases.push_back(context().add(symboli, symbolj));
          if(!_same_sign_only) {
            _bases.push_back(context().add(symboli, negative_j));
            _bases.push_back(context().add(negative_i, symbolj));
          }
          _bases.push_back(context().add(negative_i, negative_j));
        }
      }
    }
    enumerate_bounds(_bases, _bound++);
  }

  //*-- OctahedronEnumerator
  OctahedronEnumerator::OctahedronEnumerator(const Predicate *predicate,
                                             const std::vector<tf::Expr> &terms,
                                             AttributeManager &attribute_manager,
                                             tf::Context &context)
      : Enumerator(predicate, terms, attribute_manager, context),
        _has_started(false),
        _bound(0) {}

  OctahedronEnumerator::~OctahedronEnumerator() = default;

  bool OctahedronEnumerator::has_terminated() const {
    return false;
  }

  bool OctahedronEnumerator::is_finite() const {
    return false;
  }

  bool OctahedronEnumerator::is_incremental() const {
    return true;
  }

  void OctahedronEnumerator::enumerate() {
    if(!_has_started) {
      _has_started = true;
      for(std::size_t i = 0; i + 2 < terms().size(); ++i) {
        const auto &symboli = terms()[i];
        for(std::size_t j = i + 1; j + 1 < terms().size(); ++j) {
          const auto &symbolj = terms()[j];
          for(std::size_t k = j + 1; k < terms().size(); ++k) {
            const auto &symbolk = terms()[k];
            for(const auto &[first, second]: {std::pair{symboli, symbolj}, std::pair{symboli, symbolk},
                                              std::pair{symbolj, symbolk}}) {
              for(const auto &x: {first, context().neg(first)}) {
                for(const auto &y: {second, context().neg(second)}) {
                  _bases.push_back(context().add(x, y));
                }
              }
            }
            for(const auto &x: {symboli, context().neg(symboli)}) {
              for(const auto &y: {symbolj, context().neg(symbolj)}) {
                for(const auto &z: {symbolk, context().neg(symbolk)}) {
                  _bases.push_back(context().add({x, y, z}));
                }
              }
            }
          }
        }
      }
    }
    enumerate_bounds(_bases, _bound++);
  }

  //*-- PolyhedraEnumerator
  PolyhedraEnumerator::PolyhedraEnumerator(const Predicate *predicate,
                                           const std::vector<tf::Expr> &terms,
                                           AttributeManager &attribute_manager,
                                           tf::Context &context)
      : Enumerator(predicate, terms, attribute_manager, context),
        _bound(0) {}

  PolyhedraEnumerator::~PolyhedraEnumerator() = default;

  bool PolyhedraEnumerator::has_terminated() const {
    return false;
  }

  bool PolyhedraEnumerator::is_finite() const {
    return false;
  }

  bool PolyhedraEnumerator::is_incremental() const {
    return false;
  }

  void PolyhedraEnumerator::enumerate() {
    auto bound = _bound++;
    _attributes.clear();
    std::vector<std::pair<long, tf::Expr>> coefficients;
    for(long k = bound; k > 0; --k) {
      coefficients.emplace_back(-k, context().Int.value(std::to_string(-k))->expr());
      coefficients.emplace_back(k, context().Int.value(std::to_string(k))->expr());
    }
    coefficients.emplace_back(0, context().Int.value("0")->expr());

    // Enumerate the coefficient vectors in order, sharing each left side across all bounds.
    std::vector<tf::Expr> products;
    auto enumerate = [&](auto &self, long sum) -> void {
      if(products.size() == terms().size()) {
        if(sum != 0) {
          auto left = context().add(products);
          for(const auto &coefficient: coefficients) {
            auto formula = context().le(left, coefficient.second);
            _attributes.insert(attribute_manager().get_attribute(predicate(), formula));
          }
        }
        return;
      }
      const auto &term = terms()[products.size()];
      for(const auto &[value, coefficient]: coefficients) {
        products.push_back(context().mul(coefficient, term));
        self(self, sum + value);
        products.pop_back();
      }
    };
    enumerate(enumerate, 0);
  }

  //*-- Kmod0Enumerator
  Kmod0Enumerator::Kmod0Enumerator(const Predicate *predicate,
                                   const std::vector<tf::Expr> &terms,
                                   AttributeManager &attribute_manager,
                                   tf::Context &context)
      : Enumerator(predicate, terms, attribute_manager, context),
        _bound(1) {}

  Kmod0Enumerator::~Kmod0Enumerator() = default;

  bool Kmod0Enumerator::has_terminated() const {
    return false;
  }

  bool Kmod0Enumerator::is_finite() const {
    return false;
  }

  bool Kmod0Enumerator::is_incremental() const {
    return true;
  }

  void Kmod0Enumerator::enumerate() {
    auto k = ++_bound;
    auto zero = context().Int.value("0")->expr();
    auto divisor = context().Int.value(std::to_string(k))->expr();
    for(const auto &term: terms()) {
      auto f = context().eq(context().mod(term, divisor), zero);
      _attributes.insert(attribute_manager().get_attribute(predicate(), f));
    }
  }

  Enumerator *create_enumerator(AttributeDomain domain, const Predicate *predicate,
                                const std::vector<tf::Expr> &terms,
                                AttributeManager &attribute_manager, tf::Context &context) {
    // A small bucket may have no tuples for a domain, even in an infinite enumeration.
    bool binary = domain == AttributeDomain::Equality || domain == AttributeDomain::UpperBound ||
                  domain == AttributeDomain::StrictUpperBound || domain == AttributeDomain::DifferenceBound ||
                  domain == AttributeDomain::SameSignBound || domain == AttributeDomain::Octagon;
    if(domain == AttributeDomain::Empty || terms.empty() || (binary && terms.size() < 2) ||
       (domain == AttributeDomain::Octahedron && terms.size() < 3)) {
      return new EmptyEnumerator(predicate, terms, attribute_manager, context);
    } else if(domain == AttributeDomain::Equality) {
      return new EqualityEnumerator(predicate, terms, attribute_manager, context);
    } else if(domain == AttributeDomain::UpperBound) {
      return new UpperBoundEnumerator(predicate, terms, attribute_manager, context);
    } else if(domain == AttributeDomain::StrictUpperBound) {
      return new StrictUpperBoundEnumerator(predicate, terms, attribute_manager, context);
    } else if(domain == AttributeDomain::Interval) {
      return new IntervalEnumerator(predicate, terms, attribute_manager, context);
    } else if(domain == AttributeDomain::DifferenceBound) {
      return new DifferenceBoundEnumerator(predicate, terms, attribute_manager, context);
    } else if(domain == AttributeDomain::Octagon || domain == AttributeDomain::SameSignBound) {
      bool same_sign_only = domain == AttributeDomain::SameSignBound;
      return new OctagonEnumerator(predicate, terms, attribute_manager, context, same_sign_only);
    } else if(domain == AttributeDomain::Octahedron) {
      return new OctahedronEnumerator(predicate, terms, attribute_manager, context);
    } else if(domain == AttributeDomain::Polyhedra) {
      return new PolyhedraEnumerator(predicate, terms, attribute_manager, context);
    } else if(domain == AttributeDomain::Kmod0) {
      return new Kmod0Enumerator(predicate, terms, attribute_manager, context);
    }
    return nullptr;
  }

  //*-- EnumerationTerms
  EnumerationTerms::EnumerationTerms(const LearningView &view, tf::Context &, Terms indices)
      : _indices(std::move(indices)) {
    if(!_indices.empty()) {
      _buckets[index_bucket] = _indices;
    }
    for(std::size_t i = 0; i < view.dimensions.size(); ++i) {
      const auto &term = view.dimensions[i];
      const auto &bucket = view.buckets.at(i);
      if(term->sort()->is_bool()) {
        _booleans.push_back(term);
      } else if(term->sort()->is_int()) {
        if(bucket == index_quantifier_bucket) {
          _quantifiers.push_back(term);
          _buckets[index_bucket].push_back(term);
        } else {
          _buckets[bucket].push_back(term);
        }
        (bucket == data_bucket ? _data : _indices).push_back(term);
      }
    }
    if(get_options().ice.learner.mix_data_indexes) {
      _indices.insert(_indices.end(), _data.begin(), _data.end());
      _buckets.clear();
      _buckets[index_bucket] = _indices;
    }
  }

  void EnumerationTerms::create_enumerators(const Predicate *predicate, AttributeManager &manager,
                                            tf::Context &context, Enumerators &index_enumerators,
                                            Enumerators &data_enumerators) const {
    const auto &options = get_options().ice.learner;
    if(!_booleans.empty()) {
      data_enumerators.emplace_back(new BooleanEnumerator(predicate, _booleans, manager, context));
    }
    for(const auto &[bucket, terms]: _buckets) {
      bool data = bucket == data_bucket;
      auto &enumerators = data ? data_enumerators : index_enumerators;
      for(auto domain: data ? options.data_domains : options.index_domains) {
        if(!data && domain == AttributeDomain::Kmod0) {
          continue;
        }
        enumerators.emplace_back(create_enumerator(domain, predicate, terms, manager, context));
      }
    }
    if(!_quantifiers.empty() && options.index_domains.count(AttributeDomain::Kmod0)) {
      index_enumerators.emplace_back(create_enumerator(AttributeDomain::Kmod0, predicate, _quantifiers,
                                                       manager, context));
    }
  }

}
