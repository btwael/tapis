//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/attributes/enumerator.hh"

#include <iostream>
#include <stack>
#include <stdexcept>
#include <utility>
#include "termface/solvers/z3/solver.hh"
#include "hcvc/logic/termface.hh"
#include "tapis/engines/outputs.hh"

namespace tapis::HornICE::qdt {

  //*-- Enumerator
  Enumerator::Enumerator(const hcvc::Predicate *predicate, const std::vector<hcvc::Expr> &terms,
                         AttributeManager &attribute_manager, hcvc::Context &context)
      : _predicate(predicate),
        _terms(terms),
        _attribute_manager(attribute_manager),
        _context(context) {}

  Enumerator::~Enumerator() = default;

  //*-- EmptyEnumerator
  EmptyEnumerator::EmptyEnumerator(const hcvc::Predicate *predicate,
                                   const std::vector<hcvc::Expr> &terms,
                                   AttributeManager &attribute_manager, hcvc::Context &context)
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
  BooleanEnumerator::BooleanEnumerator(const hcvc::Predicate *predicate,
                                       const std::vector<hcvc::Expr> &terms,
                                       AttributeManager &attribute_manager, hcvc::Context &context)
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
    for(const auto &symbol: this->terms()) {
      auto attribute = this->attribute_manager().get_attribute(this->predicate(), symbol);
      _attributes.insert(attribute);
    }
  }

  //*-- EqualityEnumerator
  EqualityEnumerator::EqualityEnumerator(const hcvc::Predicate *predicate,
                                         const std::vector<hcvc::Expr> &terms,
                                         tapis::HornICE::qdt::AttributeManager &attribute_manager,
                                         hcvc::Context &context)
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
    for(unsigned long i = 0, lengthi = this->terms().size() - 1; i < lengthi; i++) {
      auto symboli = this->terms()[i];
      for(unsigned long j = i + 1, lengthj = this->terms().size(); j < lengthj; j++) {
        auto symbolj = this->terms()[j];
        auto attribute = this->attribute_manager().get_attribute(this->predicate(), symboli == symbolj);
        _attributes.insert(attribute);
      }
    }
  }

  //*-- UpperBoundEnumerator
  UpperBoundEnumerator::UpperBoundEnumerator(const hcvc::Predicate *predicate,
                                             const std::vector<hcvc::Expr> &terms,
                                             tapis::HornICE::qdt::AttributeManager &attribute_manager,
                                             hcvc::Context &context)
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
    if(this->terms().size() > 0) {
      for(unsigned long i = 0, lengthi = this->terms().size() - 1; i < lengthi; i++) {
        auto symboli = this->terms()[i];
        for(unsigned long j = i + 1, lengthj = this->terms().size(); j < lengthj; j++) {
          auto symbolj = this->terms()[j];
          auto attribute1 = this->attribute_manager().get_attribute(this->predicate(), symboli <= symbolj);
          auto attribute2 = this->attribute_manager().get_attribute(this->predicate(), symbolj <= symboli);
          _attributes.insert(attribute1);
          _attributes.insert(attribute2);
        }
      }
    }
  }

  //*-- StrictUpperBoundEnumerator
  StrictUpperBoundEnumerator::StrictUpperBoundEnumerator(const hcvc::Predicate *predicate,
                                                         const std::vector<hcvc::Expr> &terms,
                                                         tapis::HornICE::qdt::AttributeManager &attribute_manager,
                                                         hcvc::Context &context)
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
    for(unsigned long i = 0, lengthi = this->terms().size() - 1; i < lengthi; i++) {
      auto symboli = this->terms()[i];
      for(unsigned long j = i + 1, lengthj = this->terms().size(); j < lengthj; j++) {
        auto symbolj = this->terms()[j];
        auto attribute1 = this->attribute_manager().get_attribute(this->predicate(),
                                                                  this->context().apply("<", {symboli, symbolj}));
        auto attribute2 = this->attribute_manager().get_attribute(this->predicate(),
                                                                  this->context().apply("<", {symbolj, symboli}));
        _attributes.insert(attribute1);
        _attributes.insert(attribute2);
      }
    }
  }

  //*-- IntervalEnumerator
  IntervalEnumerator::IntervalEnumerator(const hcvc::Predicate *predicate,
                                         const std::vector<hcvc::Expr> &terms,
                                         tapis::HornICE::qdt::AttributeManager &attribute_manager,
                                         hcvc::Context &context)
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
      for(const auto &symbol: this->terms()) {
        _bases.push_back(symbol);
        _bases.push_back(-symbol);
      }
    }
    auto k = _bound++;
    for(auto &base: _bases) {
      if(k != 0) {
        auto attribute = attribute_manager().get_attribute(this->predicate(), base <= hcvc::IntegerLiteral::get(
            std::to_string(-k), base->type(), this->context()));
        _attributes.insert(attribute);
      }
      auto attribute = attribute_manager().get_attribute(this->predicate(), base <=
                                                                            hcvc::IntegerLiteral::get(std::to_string(k),
                                                                                                      base->type(),
                                                                                                      this->context()));
      _attributes.insert(attribute);
    }
  }

  //*-- DifferenceBoundEnumerator
  DifferenceBoundEnumerator::DifferenceBoundEnumerator(const hcvc::Predicate *predicate,
                                                       const std::vector<hcvc::Expr> &terms,
                                                       tapis::HornICE::qdt::AttributeManager &attribute_manager,
                                                       hcvc::Context &context)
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
      for(unsigned long i = 0, lengthi = this->terms().size() - 1; i < lengthi; i++) {
        auto symboli = this->terms()[i];
        for(unsigned long j = i + 1, lengthj = this->terms().size(); j < lengthj; j++) {
          auto symbolj = this->terms()[j];
          _bases.push_back(symboli - symbolj);
          _bases.push_back(symbolj - symboli);
        }
      }
    }
    auto k = _bound++;
    for(auto &base: _bases) {
      if(k != 0) {
        auto attribute = attribute_manager().get_attribute(this->predicate(), base <= hcvc::IntegerLiteral::get(
            std::to_string(-k), base->type(), this->context()));
        _attributes.insert(attribute);
      }
      auto attribute = attribute_manager().get_attribute(this->predicate(), base <=
                                                                            hcvc::IntegerLiteral::get(std::to_string(k),
                                                                                                      base->type(),
                                                                                                      this->context()));
      _attributes.insert(attribute);
    }
  }

  //*-- OctagonEnumerator
  OctagonEnumerator::OctagonEnumerator(const hcvc::Predicate *predicate,
                                       const std::vector<hcvc::Expr> &terms,
                                       tapis::HornICE::qdt::AttributeManager &attribute_manager,
                                       hcvc::Context &context)
      : Enumerator(predicate, terms, attribute_manager, context),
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
      if(this->terms().size() >= 1) {
        for(unsigned long i = 0, lengthi = this->terms().size() - 1; i < lengthi; i++) {
          auto symboli = this->terms()[i];
          for(unsigned long j = i + 1, lengthj = this->terms().size(); j < lengthj; j++) {
            auto symbolj = this->terms()[j];
            _bases.push_back(symboli + symbolj);
            _bases.push_back(symboli + (-symbolj));
            _bases.push_back((-symboli) + symbolj);
            _bases.push_back((-symboli) + (-symbolj));
          }
        }
      }
    }
    auto k = _bound++;
    for(auto &base: _bases) {
      if(k != 0) {
        auto attribute = attribute_manager().get_attribute(this->predicate(), base <= hcvc::IntegerLiteral::get(
            std::to_string(-k), base->type(), this->context()));
        _attributes.insert(attribute);
      }
      auto attribute = attribute_manager().get_attribute(this->predicate(), base <=
                                                                            hcvc::IntegerLiteral::get(std::to_string(k),
                                                                                                      base->type(),
                                                                                                      this->context()));
      _attributes.insert(attribute);
    }
  }

  //*-- OctahedronEnumerator
  OctahedronEnumerator::OctahedronEnumerator(const hcvc::Predicate *predicate,
                                             const std::vector<hcvc::Expr> &terms,
                                             unsigned long n,
                                             tapis::HornICE::qdt::AttributeManager &attribute_manager,
                                             hcvc::Context &context)
      : Enumerator(predicate, terms, attribute_manager, context),
        _has_started(false),
        _bound(0), _n(n) {}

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
      for(unsigned long i = 0, lengthi = this->terms().size() - 2; i < lengthi; i++) {
        auto symboli = this->terms()[i];
        for(unsigned long j = i + 1, lengthj = this->terms().size() - 1; j < lengthj; j++) {
          auto symbolj = this->terms()[j];
          for(unsigned long k = j + 1, lengthk = this->terms().size(); k < lengthk; k++) {
            auto symbolk = this->terms()[k];
            _bases.push_back(symboli + symbolj);
            _bases.push_back(symboli + (-symbolj));
            _bases.push_back((-symboli) + symbolj);
            _bases.push_back((-symboli) + (-symbolj));

            _bases.push_back(symboli + symbolk);
            _bases.push_back(symboli + (-symbolk));
            _bases.push_back((-symboli) + symbolk);
            _bases.push_back((-symboli) + (-symbolk));

            _bases.push_back(symbolj + symbolk);
            _bases.push_back(symbolj + (-symbolk));
            _bases.push_back((-symbolj) + symbolk);
            _bases.push_back((-symbolj) + (-symbolk));

            _bases.push_back(symboli + symbolj + symbolk);
            _bases.push_back(symboli + symbolj + (-symbolk));
            _bases.push_back(symboli + (-symbolj) + symbolk);
            _bases.push_back(symboli + (-symbolj) + (-symbolk));
            _bases.push_back((-symboli) + symbolj + symbolk);
            _bases.push_back((-symboli) + symbolj + (-symbolk));
            _bases.push_back((-symboli) + (-symbolj) + symbolk);
            _bases.push_back((-symboli) + (-symbolj) + (-symbolk));
          }
        }
      }
    }
    auto k = _bound++;
    for(auto &base: _bases) {
      if(k != 0) {
        auto attribute = attribute_manager().get_attribute(this->predicate(), base <= hcvc::IntegerLiteral::get(
            std::to_string(-k), base->type(), this->context()));
        _attributes.insert(attribute);
      }
      auto attribute = attribute_manager().get_attribute(this->predicate(), base <=
                                                                            hcvc::IntegerLiteral::get(std::to_string(k),
                                                                                                      base->type(),
                                                                                                      this->context()));
      _attributes.insert(attribute);
    }
  }

  //*-- PolyhedraEnumerator
  PolyhedraEnumerator::PolyhedraEnumerator(const hcvc::Predicate *predicate,
                                           const std::vector<hcvc::Expr> &terms,
                                           tapis::HornICE::qdt::AttributeManager &attribute_manager,
                                           hcvc::Context &context)
      : Enumerator(predicate, terms, attribute_manager, context),
        _has_started(false),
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
    if(!_has_started) {
      _has_started = true;
    }
    auto _k = _bound++;
    _attributes.clear();
    // make all possible combinations
    std::list<std::vector<long>> combinations;
    for(unsigned int i = 0; i <= this->terms().size(); i++) {
      if(i == 0) {
        for(long k = -_k; k <= _k; k++) {
          combinations.emplace_back(std::vector<long>({(long) k}));
          combinations.emplace_back(std::vector<long>({-((long) k)}));
        }
      } else {
        std::list<std::vector<long>> new_combinations;
        for(auto &combination: combinations) {
          for(long k = -_k; k <= _k; k++) {
            auto new_comb1 = combination;
            new_comb1.push_back((long) k);
            auto new_comb2 = combination;
            new_comb2.push_back(-((long) k));
            new_combinations.push_back(new_comb1);
            new_combinations.push_back(new_comb2);
          }
        }
        combinations = new_combinations;
      }
    }

    for(auto &combination: combinations) {
      auto sum = combination[0];
      auto term =
          hcvc::IntegerLiteral::get(std::to_string(combination[0]), this->terms()[0]->type(), this->context()) *
          this->terms()[0];
      for(unsigned long i = 1; i < this->terms().size(); i++) {
        sum += combination[i];
        term = term +
               hcvc::IntegerLiteral::get(std::to_string(combination[i]), this->terms()[i]->type(), this->context()) *
               this->terms()[i];
      }
      if(sum == 0) {
        continue;
      }
      auto attribute = attribute_manager().get_attribute(this->predicate(), term <= hcvc::IntegerLiteral::get(
          std::to_string(combination[combination.size() - 1]), term->type(), this->context()));
      _attributes.insert(attribute);
    }
  }

  //*-- Kmod0Enumerator
  Kmod0Enumerator::Kmod0Enumerator(const hcvc::Predicate *predicate,
                                   const std::vector<hcvc::Expr> &terms,
                                   tapis::HornICE::qdt::AttributeManager &attribute_manager,
                                   hcvc::Context &context)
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
    auto zero = hcvc::IntegerLiteral::get("0", context().type_manager().int_type(), this->context());
    for(auto &term: this->terms()) {
      auto kv = hcvc::IntegerLiteral::get(std::to_string(k), term->type(), this->context());
      auto f = context().apply("mod", {term, kv}) == zero;
      auto attribute = attribute_manager().get_attribute(this->predicate(), f);
      _attributes.insert(attribute);
      /*
      for(unsigned long c = 0; c < k; c++) {
        auto cc = hcvc::IntegerLiteral::get(std::to_string(c), context().type_manager().int_type(), this->context());
        auto f = context().apply("mod", {term, kv}) == cc;
        auto attribute = attribute_manager().get_attribute(this->predicate(), f);
        _attributes.insert(attribute);
      }
       */
    }
  }

  //*-- PropertyAccessAnalyzer
  PropertyAccessAnalyzer::PropertyAccessAnalyzer() : _look_accesses(false) {
    _stack.emplace(std::vector<hcvc::Expr>());
  }

  std::vector<std::pair<std::vector<hcvc::Expr>, std::vector<std::pair<hcvc::Expr, hcvc::Expr>>>>
  PropertyAccessAnalyzer::analyze(const hcvc::Expr &f) {
    f->accept(*this);
    return _results;
  }

  void PropertyAccessAnalyzer::visit(std::shared_ptr<hcvc::OperatorApplication> term) {
    auto op_name = term->operat0r()->name();
    if(_look_accesses && op_name == "[]" && term->arguments().size() == 2) {
      _accesses.push_back(std::make_pair(term->arguments()[0], term->arguments()[1]));
      return;
    }
    if(_stack.size() > 1) {
      std::vector<std::string> ops = {"<=", "<", ">", ">=", "="};
      _look_accesses = true;
      for(auto &arg: term->arguments()) {
        arg->accept(*this);
      }
      _results.emplace_back(_stack.top(), _accesses);
      _accesses.clear();
      _look_accesses = false;
    }
    for(auto &arg: term->arguments()) {
      arg->accept(*this);
    }
  }

  void PropertyAccessAnalyzer::visit(std::shared_ptr<hcvc::BooleanLiteral> term) {}

  void PropertyAccessAnalyzer::visit(std::shared_ptr<hcvc::Constant> term) {}

  void PropertyAccessAnalyzer::visit(std::shared_ptr<hcvc::ArrayLiteral> term) {}

  void PropertyAccessAnalyzer::visit(std::shared_ptr<hcvc::IntegerLiteral> term) {}

  void PropertyAccessAnalyzer::visit(std::shared_ptr<hcvc::QuantifiedFormula> term) {
    auto qvars = _stack.top();
    qvars.insert(qvars.end(), term->quantifiers().begin(), term->quantifiers().end());
    _stack.push(qvars);
    term->formula()->accept(*this);
    _stack.pop();
  }

  void PropertyAccessAnalyzer::visit(std::shared_ptr<hcvc::PredicateApplication> term) {}

  //*-- PropertyAttributeAnalyzer
  PropertyAttributeAnalyzer::PropertyAttributeAnalyzer(QuantifierManager &quantifier_manager,
                                                       AttributeManager &attribute_manager)
      : _quantifier_manager(quantifier_manager),
        _attribute_manager(attribute_manager) {}

  bool appears(hcvc::Expr &ex, std::vector<hcvc::Expr> &q) {
    if(ex->kind() != hcvc::TermKind::Constant) {
      return false;
    }
    auto exc = std::dynamic_pointer_cast<hcvc::Constant>(ex);
    for(auto &k: q) {
      auto c = std::dynamic_pointer_cast<hcvc::Constant>(k);
      if(exc->name() == c->name()) {
        return true;
      }
    }
    return false;
  }

  std::vector<const Attribute *>
  PropertyAttributeAnalyzer::analyze(const hcvc::ClauseSet &clauses, const hcvc::Predicate *predicate,
                                     const LearningView &view) {
    std::vector<const Attribute *> attributes;
    for(auto clause: clauses.to_set()) {
      auto results = PropertyAccessAnalyzer().analyze(clause->phi_expr());
      for(auto r: results) {
        auto q = r.first;
        if(!r.second.empty()) {
          auto array1 = std::dynamic_pointer_cast<hcvc::VariableConstant>(r.second[0].first)->variable();
          auto access1 = r.second[0].second;
          if(r.second.size() > 1) {
            auto array2 = std::dynamic_pointer_cast<hcvc::VariableConstant>(r.second[1].first)->variable();
            auto access2 = r.second[1].second;
            if(!appears(access1, q) || !appears(access2, q)) {
              for(auto &qi1: _quantifier_manager.quantifiers(predicate)) {
                if(qi1->array != array1) continue;
                auto k1 = hcvc::VariableConstant::create(qi1->quantifier, 0, _quantifier_manager.context());
                for(auto &qi2: _quantifier_manager.quantifiers(predicate)) {
                  if(qi2->array != array2) continue;
                  auto k2 = hcvc::VariableConstant::create(qi2->quantifier, 0, _quantifier_manager.context());
                  auto qf = _quantifier_manager.context().apply("=", {k1, access1}) &&
                            _quantifier_manager.context().apply("=", {k2, access2});
                  auto qff = hcvc::QuantifiedFormula::create(hcvc::Quantifier::Exists, q, qf,
                                                             _quantifier_manager.context());

                  termface::core::Context context;
                  hcvc::Termface translator(context);
                  termface::solvers::z3::Solver solver(context);
                  auto formula = translator.encode(qff);
                  hcvc::Expr constraint;
                  try {
                    constraint = translator.decode(solver.qe(formula), _quantifier_manager.context());
                  } catch(const std::logic_error &error) {
                    // A residual quantifier cannot be used as a decision-tree attribute.
                    std::cerr << "Skipping unsupported attribute projection (" << error.what() << ")\n";
                    continue;
                  } catch(const std::runtime_error &error) {
                    std::cerr << "Skipping failed attribute projection (" << error.what() << ")\n";
                    continue;
                  }
                  if(auto projected = project_term(view, constraint)) {
                    auto attr = _attribute_manager.get_attribute(predicate, *projected);
                    attr->_level = 5;
                    attributes.push_back(attr);
                  }
                }
              }
            }
          } else {

          }
        }
      }
    }
    return attributes;
  }

  //*-- PatternExtractor
  std::pair<std::vector<hcvc::Expr>, std::vector<hcvc::Expr>>
  PatternExtractor::extract(const hcvc::ClauseSet &clauses) {
    for(auto &clause: clauses.to_set()) {
      clause->phi_expr()->accept(*this);
    }
    return _results;
  }

  void PatternExtractor::visit(std::shared_ptr<hcvc::OperatorApplication> term) {
    auto op_name = term->operat0r()->name();
    if(op_name == "[]") { // a[i] or a[i] = v
      auto i = term->arguments()[1];
      if(i->kind() != hcvc::TermKind::Constant) {
        _results.first.push_back(i);
      }
      return;
    }
    for(auto &arg: term->arguments()) {
      arg->accept(*this);
    }
  }

  void PatternExtractor::visit(std::shared_ptr<hcvc::BooleanLiteral> term) {}

  void PatternExtractor::visit(std::shared_ptr<hcvc::Constant> term) {}

  void PatternExtractor::visit(std::shared_ptr<hcvc::ArrayLiteral> term) {}

  void PatternExtractor::visit(std::shared_ptr<hcvc::IntegerLiteral> term) {}

  void PatternExtractor::visit(std::shared_ptr<hcvc::QuantifiedFormula> term) {
  }

  void PatternExtractor::visit(std::shared_ptr<hcvc::PredicateApplication> term) {}

  //*-- EnumerationAttributeSynthesizer
  EnumerationAttributeSynthesizer::EnumerationAttributeSynthesizer(QuantifierManager &quantifier_manager)
      : _quantifier_manager(quantifier_manager) {}

  EnumerationAttributeSynthesizer::~EnumerationAttributeSynthesizer() {
  }

  void EnumerationAttributeSynthesizer::set_predicate(const std::set<const hcvc::Predicate *> &predicates) {
    _predicates = predicates;
  }

  Enumerator *create_enumerator(AttributeDomain domain, const hcvc::Predicate *predicate,
                                const std::vector<hcvc::Expr> &terms,
                                AttributeManager &attribute_manager, hcvc::Context &context) {
    // A small bucket may have no tuples for a domain, even in an infinite enumeration.
    bool binary = domain == AttributeDomain::Equality || domain == AttributeDomain::UpperBound ||
                  domain == AttributeDomain::StrictUpperBound || domain == AttributeDomain::DifferenceBound ||
                  domain == AttributeDomain::Octagon;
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
    } else if(domain == AttributeDomain::Octagon) {
      return new OctagonEnumerator(predicate, terms, attribute_manager, context);
    } else if(domain == AttributeDomain::Octahedron) {
      return new OctahedronEnumerator(predicate, terms, 3, attribute_manager, context);
    } else if(domain == AttributeDomain::Polyhedra) {
      return new PolyhedraEnumerator(predicate, terms, attribute_manager, context);
    } else if(domain == AttributeDomain::Kmod0) {
      return new Kmod0Enumerator(predicate, terms, attribute_manager, context);
    }
    return nullptr;
  }

  //*-- EnumerationTerms
  EnumerationTerms::EnumerationTerms(const LearningView &view, hcvc::Context &context, Terms indices)
      : _indices(std::move(indices)) {
    if(!_indices.empty()) {
      _buckets[index_bucket] = _indices;
    }
    for(std::size_t i = 0; i < view.dimensions.size(); ++i) {
      auto variable = view.dimensions[i];
      auto term = hcvc::VariableConstant::create(variable, 0, context);
      const auto &bucket = view.buckets.at(i);
      if(variable->type()->is_bool()) {
        _booleans.push_back(term);
      } else if(variable->type()->is_int()) {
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

  void EnumerationTerms::create_enumerators(const hcvc::Predicate *predicate, AttributeManager &manager,
                                            hcvc::Context &context, Enumerators &index_enumerators,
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

  void EnumerationAttributeSynthesizer::setup(const LearningViews &views) {
    for(auto predicate: _predicates) {
      const auto &view = views.at(predicate);
      if(get_options().ice.learner.attr_from_spec) {
        PropertyAttributeAnalyzer analyzer(_quantifier_manager, attribute_manager());
        auto attrs = analyzer.analyze(get_outputs().clauses, predicate, view);
        _init_idx_attributes[predicate].insert(attrs.begin(), attrs.end());
      }

      EnumerationTerms terms(view, context());
      terms.create_enumerators(predicate, attribute_manager(), context(), _index_enumerators[predicate],
                               _data_enumerators[predicate]);
    }
    generate_attributes();
  }

  bool EnumerationAttributeSynthesizer::generate_attributes() {
    bool active = false;
    for(auto predicate: _predicates) {
      for(auto *enumerators: {&_index_enumerators[predicate], &_data_enumerators[predicate]}) {
        for(const auto &enumerator: *enumerators) {
          if(!enumerator->has_terminated()) {
            enumerator->enumerate();
            active = true;
          }
        }
      }
    }
    return active;
  }

  std::pair<std::set<const Attribute *>, std::set<const Attribute *>>
  EnumerationAttributeSynthesizer::attributes(const hcvc::Predicate *predicate) const {
    std::pair<std::set<const Attribute *>, std::set<const Attribute *>> res;
    if(auto attrs = _init_idx_attributes.find(predicate); attrs != _init_idx_attributes.end()) {
      res.first.insert(attrs->second.begin(), attrs->second.end());
    }
    for(const auto &enumerator: _index_enumerators.at(predicate)) {
      res.first.insert(enumerator->attributes().begin(), enumerator->attributes().end());
    }
    for(const auto &enumerator: _data_enumerators.at(predicate)) {
      res.second.insert(enumerator->attributes().begin(), enumerator->attributes().end());
    }
    return res;
  }

}
