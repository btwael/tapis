//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "attribute_manager.hh"
#include "attribute_source.hh"
#include "enumeration_terms.hh"
#include "program_term_analysis.hh"

namespace tapis::HornICE::qdt {

  //*-- AttributeSynthesizer
  /// Reuse the program terms across changes to the learning views.
  class AttributeSynthesizer: public AttributeSource {
  public:
    AttributeSynthesizer(QuantifierManager &quantifiers, const LearningViews &views);

    //*- properties

    const Attributes &attributes() const override { return _manager.attributes(); }

    inline unsigned long initial_value_bound() const { return _program.initial_value_bound(); }

    //*- methods

    void reset(const LearningViews &views);

    /// Split a tied group using only the domains configured for its predicate.
    bool refine(const UnresolvedGroups &groups) override;

  private:
    const QuantifierManager &_quantifiers;
    const ProgramTermAnalysis _program;
    AttributeManager _manager;
    std::map<const Predicate *, EnumerationTerms::Enumerators> _enumerators;
  };

} // namespace tapis::HornICE::qdt
