//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/analysis/absint/domain.hh"

#include <stdexcept>
#include "tapis/analysis/absint/domains/apron.hh"
#include "tapis/analysis/absint/domains/bool_equality.hh"
#include "tapis/analysis/absint/domains/product.hh"

namespace tapis::analysis::absint {

  std::unique_ptr<AbstractDomain> make_domain(AbsIntDomain kind, termface::core::Context &context) {
    ApronDomain::Kind numeric;
    switch(kind) {
      case AbsIntDomain::Bool:
        return std::make_unique<BoolEqualityDomain>(context);
      case AbsIntDomain::Box:
        numeric = ApronDomain::Kind::box;
        break;
      case AbsIntDomain::Octagon:
        numeric = ApronDomain::Kind::oct;
        break;
      case AbsIntDomain::Polka:
        numeric = ApronDomain::Kind::polka;
        break;
      default:
        throw std::invalid_argument("Unknown abstract interpretation domain");
    }

    std::vector<std::unique_ptr<AbstractDomain>> domains;
    domains.push_back(std::make_unique<BoolEqualityDomain>(context));
    domains.push_back(std::make_unique<ApronDomain>(numeric, context));
    return std::make_unique<ProductDomain>(std::move(domains), context);
  }

} // namespace tapis::analysis::absint
