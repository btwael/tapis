//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/engines/hornice/qdt/quantifier.hh"
#include "enumerator.hh"

namespace tapis::HornICE::qdt {

  //*-- NewAttributeSynthesizer
  class NewAttributeSynthesizer: public AttributeSynthesizer {
  public:
    inline explicit NewAttributeSynthesizer(QuantifierManager &quantifier_manager)
        : _quantifier_manager(quantifier_manager) {}

    ~NewAttributeSynthesizer() override;

    //*- properties

    inline unsigned long initial_value_bound() const { return _initial_value_bound; }

    //*- methods

    void set_predicate(const std::set<const Predicate *> &predicates) override;

    void setup(const LearningViews &views) override;

    std::pair<std::set<const Attribute *>, std::set<const Attribute *>>
    attributes(const Predicate *predicate) const override;

    bool generate_attributes() override;

  private:
    std::set<const Predicate *> _predicates;
    std::map<const Predicate *, std::set<const Attribute *>> _init_index_attributes;
    std::map<const Predicate *, std::vector<std::unique_ptr<Enumerator>>> _index_enumerators;
    std::map<const Predicate *, std::vector<std::unique_ptr<Enumerator>>> _data_enumerators;
    QuantifierManager &_quantifier_manager;
    unsigned long _initial_value_bound = 0;
  };

} // namespace tapis::HornICE::qdt
