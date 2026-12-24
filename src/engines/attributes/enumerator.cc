//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/attributes/enumerator.hh"

#include "tapis/engines/attributes/domains/comparison.hh"
#include "tapis/engines/attributes/domains/difference.hh"
#include "tapis/engines/attributes/domains/equality.hh"
#include "tapis/engines/attributes/domains/interval.hh"
#include "tapis/engines/attributes/domains/modulo.hh"
#include "tapis/engines/attributes/domains/octagon.hh"
#include "tapis/engines/attributes/domains/octahedron.hh"
#include "tapis/engines/attributes/domains/polyhedra.hh"

namespace tapis::HornICE::qdt {

  namespace {

    //*-- EmptyEnumerator
    class EmptyEnumerator: public Enumerator {
    public:
      using Enumerator::Enumerator;

      //*- properties

      bool has_terminated() const override { return true; }

      //*- methods

      void enumerate() override {}
    };

  } // namespace

  //*-- Enumerator
  Enumerator::Enumerator(const Predicate *predicate, const Terms &terms, AttributeManager &manager,
                         tf::Context &context)
      : _context(context), _predicate(predicate), _manager(manager), _terms(terms) {}

  //*-- FiniteEnumerator
  void FiniteEnumerator::enumerate() {
    if(_done) { return; }
    generate();
    _done = true;
  }

  //*-- create_enumerator()
  std::unique_ptr<Enumerator> create_enumerator(AttributeDomain domain, const Predicate *predicate,
                                                const Enumerator::Terms &terms, AttributeManager &manager,
                                                tf::Context &context) {
    // An undersized bucket has no candidates, even for an infinite domain.
    if(!terms.empty()) {
      switch(domain) {
        case AttributeDomain::Empty:
          break;
        case AttributeDomain::Equality:
          if(terms.size() < 2) { break; }
          return std::make_unique<EqualityEnumerator>(predicate, terms, manager, context);
        case AttributeDomain::UpperBound:
          if(terms.size() < 2) { break; }
          return std::make_unique<UpperBoundEnumerator>(predicate, terms, manager, context);
        case AttributeDomain::StrictUpperBound:
          if(terms.size() < 2) { break; }
          return std::make_unique<StrictUpperBoundEnumerator>(predicate, terms, manager, context);
        case AttributeDomain::Interval:
          return std::make_unique<IntervalEnumerator>(predicate, terms, manager, context);
        case AttributeDomain::DifferenceBound:
          if(terms.size() < 2) { break; }
          return std::make_unique<DifferenceBoundEnumerator>(predicate, terms, manager, context);
        case AttributeDomain::SameSignBound:
        case AttributeDomain::Octagon:
          if(terms.size() < 2) { break; }
          return std::make_unique<OctagonEnumerator>(predicate, terms, manager, context,
                                                     domain == AttributeDomain::SameSignBound);
        case AttributeDomain::Octahedron:
          if(terms.size() < 3) { break; }
          return std::make_unique<OctahedronEnumerator>(predicate, terms, manager, context);
        case AttributeDomain::Polyhedra:
          return std::make_unique<PolyhedraEnumerator>(predicate, terms, manager, context);
        case AttributeDomain::Kmod0:
          return std::make_unique<Kmod0Enumerator>(predicate, terms, manager, context);
      }
    }
    return std::make_unique<EmptyEnumerator>(predicate, terms, manager, context);
  }

} // namespace tapis::HornICE::qdt
