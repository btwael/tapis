//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "attribute.hh"
#include "enumerator.hh"

namespace tapis::HornICE::qdt {

  //*-- NewAttributeSynthesizer
  class NewAttributeSynthesizer: public AttributeSynthesizer {
  public:
    inline explicit NewAttributeSynthesizer(QuantifierManager &quantifier_manager)
        : _quantifier_manager(quantifier_manager) {}

    ~NewAttributeSynthesizer() override;

    //*- methods

    void set_predicate(const std::set<const hcvc::Predicate *> &predicates) override;

    void setup(const LearningViews &views) override;

    std::pair<std::set<const Attribute *>, std::set<const Attribute *>>
    attributes(const hcvc::Predicate *predicate) const override;

    bool generate_attributes() override;

  private:
    std::set<const hcvc::Predicate *> _predicates;
    std::map<const hcvc::Predicate *, std::set<const Attribute *>> _init_index_attributes;
    std::map<const hcvc::Predicate *, std::set<const Attribute *>> _init_data_attributes;
    std::map<const hcvc::Predicate *, std::vector<std::unique_ptr<Enumerator>>> _index_enumerators;
    std::map<const hcvc::Predicate *, std::vector<std::unique_ptr<Enumerator>>> _data_enumerators;
    QuantifierManager &_quantifier_manager;
  };

}
