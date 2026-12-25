//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <string>
#include "tapis/aggregation/term.hh"

namespace tapis::io {

  //*-- AggregateDefinition
  /// SizedArray exports use clipped prefixes. Native arrays use intervals
  /// so that a negative lower bound retains its ordinary integer meaning.
  struct AggregateDefinition {
    using Kind = aggregation::Term::Kind;
    enum class Form { prefix, interval };

    Kind kind;
    Form form;

    //*- methods

    std::string name() const;

    std::string definition(const std::string &symbol) const;
  };

} // namespace tapis::io
