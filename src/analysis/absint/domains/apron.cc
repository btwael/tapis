//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/analysis/absint/domains/apron.hh"

#include <cfenv>
#include <map>
#include <optional>
#include <stdexcept>
#include <gmpxx.h>
#include <ap_abstract1.h>
#include <box.h>
#include <oct.h>
#include <pk.h>

namespace tapis::analysis::absint {

  namespace tf = termface::core;

  struct LinearExpression {
    std::map<tf::Expr, mpz_class> coefficients;
    mpz_class constant = 0;

    // Add a scaled linear expression while eliminating zero coefficients.
    void add(const LinearExpression &other, const mpz_class &scale = 1) {
      constant += scale * other.constant;
      for(const auto &[variable, coefficient]: other.coefficients) {
        auto &current = coefficients[variable];
        current += scale * coefficient;
        if(current == 0) { coefficients.erase(variable); }
      }
    }

    // Scale all coefficients and the constant exactly.
    void scale(const mpz_class &factor) {
      constant *= factor;
      if(factor == 0) { coefficients.clear(); }
      for(auto &[_, coefficient]: coefficients) { coefficient *= factor; }
    }
  };

  // An array dimension denotes its length, never its contents. Stores preserve
  // that dimension, and literal lengths can be evaluated exactly.
  static std::optional<LinearExpression> _length(const tf::Expr &array, const Variables &variables) {
    if(array->is_literal()) {
      auto &context = array->context();
      auto size = context.eval(context.SizedArray.size(array));
      if(auto literal = std::dynamic_pointer_cast<tf::Literal>(size)) {
        return LinearExpression{{}, mpz_class(literal->value()->to_string(), 10)};
      }
    }
    auto application = std::dynamic_pointer_cast<tf::OpAppExpr>(array);
    if(application != nullptr && application->$operator() == array->context().SizedArray.operators.store.get()) {
      return _length(application->arguments().front(), variables);
    }
    if(variables.contains(array)) { return LinearExpression{{{array, 1}}, 0}; }
    return std::nullopt;
  }

  // Translate only genuinely linear integer arithmetic over tracked variables.
  static std::optional<LinearExpression> _linear(const tf::Expr &expr, const Variables &variables) {
    if(!expr->sort()->is_int()) { return std::nullopt; }
    if(auto literal = std::dynamic_pointer_cast<tf::Literal>(expr)) {
      return LinearExpression{{}, mpz_class(literal->value()->to_string(), 10)};
    }
    if(expr->is_constant() && variables.contains(expr)) { return LinearExpression{{{expr, 1}}, 0}; }
    auto application = std::dynamic_pointer_cast<tf::OpAppExpr>(expr);
    if(application == nullptr) { return std::nullopt; }
    if(application->$operator() == expr->context().SizedArray.operators.size.get()) {
      return _length(application->arguments().front(), variables);
    }
    const auto &name = application->$operator()->name();
    if(name != "+" && name != "-" && name != "*") { return std::nullopt; }
    LinearExpression result;
    bool first = true;
    for(const auto &argument: application->arguments()) {
      auto value = _linear(argument, variables);
      if(!value) { return std::nullopt; }
      if(first) {
        result = std::move(*value);
        first = false;
      } else if(name == "*") {
        if(!result.coefficients.empty() && !value->coefficients.empty()) { return std::nullopt; }
        if(value->coefficients.empty()) {
          result.scale(value->constant);
        } else {
          value->scale(result.constant);
          result = std::move(*value);
        }
      } else {
        result.add(*value, name == "-" ? -1 : 1);
      }
    }
    if(name == "-" && application->arguments().size() == 1) { result.scale(-1); }
    return result;
  }

  // Read only finite scalar coefficients without rounding them to machine integers.
  static std::optional<mpq_class> _coefficient(ap_coeff_t *coefficient) {
    if(coefficient->discr != AP_COEFF_SCALAR || ap_scalar_infty(coefficient->val.scalar)) { return std::nullopt; }
    mpq_class result;
    if(ap_mpq_set_scalar(result.get_mpq_t(), coefficient->val.scalar, GMP_RNDN) != 0) { return std::nullopt; }
    return result;
  }

  struct Constraints {
    ap_lincons1_array_t value;
    // Take ownership of a native linear-constraint array.
    explicit Constraints(ap_lincons1_array_t value) : value(value) {}
    // Release native coefficients, expressions, and the referenced environment.
    ~Constraints() { ap_lincons1_array_clear(&value); }
  };

  struct ApronDomain::Implementation: public std::enable_shared_from_this<Implementation> {
    using Environment = std::unique_ptr<ap_environment_t, decltype(&ap_environment_free)>;

    struct Element: public AbstractValue {
      std::shared_ptr<Implementation> owner;
      mutable ap_abstract1_t value;

      // Retain the manager for as long as this native value exists.
      Element(std::shared_ptr<Implementation> owner, ap_abstract1_t value) : owner(std::move(owner)), value(value) {}
      // Release the native value before releasing its manager.
      ~Element() override {
        if(value.abstract0) { ap_abstract1_clear(owner->manager, &value); }
      }
    };

    std::fenv_t saved_environment;
    ap_manager_t *manager;
    std::unordered_map<tf::Expr, std::string> names;
    std::map<std::string, tf::Expr> expressions;

    // The linked APRON library selects the arithmetic for each manager.
    explicit Implementation(Kind kind) {
      // Floating-point bounds require upward rounding. APRON's constructors
      // only warn on failure, so check before trusting an abstract state.
      if(std::fegetenv(&saved_environment) != 0) {
        throw std::runtime_error("Cannot save the floating-point environment");
      }
      if(kind != Kind::polka && !ap_fpu_init()) {
        std::fesetenv(&saved_environment);
        throw std::runtime_error("APRON cannot enable upward rounding");
      }
      manager = kind == Kind::box   ? box_manager_alloc()
                : kind == Kind::oct ? oct_manager_alloc()
                                    : pk_manager_alloc(false);
      for(int exception = AP_EXC_NONE + 1; exception < AP_EXC_SIZE; ++exception) {
        ap_manager_set_abort_if_exception(manager, static_cast<ap_exc_t>(exception), false);
      }
    }

    ~Implementation() {
      ap_manager_free(manager);
      std::fesetenv(&saved_environment);
    }

    // Assign stable private names independently of printed SMT identifiers.
    ap_var_t name(const tf::Expr &variable) {
      auto [entry, inserted] = names.try_emplace(variable, "v" + std::to_string(names.size()));
      if(inserted) { expressions.emplace(entry->second, variable); }
      return const_cast<char *>(entry->second.c_str());
    }

    // Build a native environment containing only supported integer dimensions.
    Environment environment(const Variables &variables) {
      std::vector<ap_var_t> dimensions;
      for(const auto &variable: variables) {
        if(variable->sort()->is_int() || variable->sort()->is_sized_array()) { dimensions.push_back(name(variable)); }
      }
      return Environment(ap_environment_alloc(dimensions.data(), dimensions.size(), nullptr, 0), ap_environment_free);
    }

    // Propagate native failures instead of trusting an invalid abstract result.
    void check() const {
      if(manager->result.exn != AP_EXC_NONE) { throw std::runtime_error("APRON operation failed"); }
    }

    // Adopt a native result with manager-safe lifetime and failure checking.
    Value take(ap_abstract1_t value) {
      auto result = std::make_unique<Element>(shared_from_this(), value);
      check();
      return result;
    }

    // Require a value from this manager before applying native operations.
    ap_abstract1_t *get(const AbstractValue &value) const {
      auto element = dynamic_cast<const Element *>(&value);
      if(!element || element->owner.get() != this) {
        throw std::invalid_argument("incompatible abstract domain value");
      }
      return &element->value;
    }

    struct Constraint {
      LinearExpression expression;
      ap_constyp_t kind;
    };

    // Batch the linear conjuncts. Abstracting x = 5 and y = x separately
    // discards the second constraint entirely in the interval domain.
    Value conjunction(const std::vector<Constraint> &atoms, const Variables &variables) {
      auto env = environment(variables);
      if(atoms.empty()) return take(ap_abstract1_top(manager, env.get()));
      Constraints constraints(ap_lincons1_array_make(env.get(), atoms.size()));
      for(std::size_t i = 0; i < atoms.size(); ++i) {
        const auto &[expression, kind] = atoms[i];
        auto linear = ap_linexpr1_make(env.get(), AP_LINEXPR_SPARSE, expression.coefficients.size());
        // Pass exact inputs so APRON can round bounds outwards when converting to double.
        for(const auto &[variable, coefficient]: expression.coefficients) {
          mpq_class exact = coefficient;
          ap_coeff_set_scalar_mpq(ap_linexpr1_coeffref(&linear, name(variable)), exact.get_mpq_t());
        }
        mpq_class constant = expression.constant;
        ap_coeff_set_scalar_mpq(ap_linexpr1_cstref(&linear), constant.get_mpq_t());
        auto constraint = ap_lincons1_make(kind, &linear, nullptr);
        ap_lincons1_array_set(&constraints.value, i, &constraint);
      }
      return take(ap_abstract1_of_lincons_array(manager, env.get(), &constraints.value));
    }
  };

  //*-- ApronDomain
  ApronDomain::ApronDomain(Kind kind, tf::Context &context)
      : _implementation(std::make_shared<Implementation>(kind)), _context(context) {}

  ApronDomain::~ApronDomain() = default;

  Variables ApronDomain::select(const Variables &variables) const {
    Variables result;
    for(const auto &variable: variables) {
      if(variable->sort()->is_int() || variable->sort()->is_sized_array()) { result.insert(variable); }
    }
    return result;
  }

  AbstractDomain::Value ApronDomain::bottom(const Variables &variables) const {
    auto env = _implementation->environment(variables);
    return _implementation->take(ap_abstract1_bottom(_implementation->manager, env.get()));
  }

  bool ApronDomain::is_bottom(const AbstractValue &value) const {
    auto &impl = *_implementation;
    bool result = ap_abstract1_is_bottom(impl.manager, impl.get(value));
    impl.check();
    return result;
  }

  AbstractDomain::Value ApronDomain::abstract_formula(const tf::Expr &formula, const Variables &variables) const {
    std::vector<tf::Expr> terms{formula};
    auto zero = _context.Int.value("0")->expr();
    for(const auto &variable: variables) {
      // Sized arrays have nonnegative length, including guard-only locals.
      if(variable->sort()->is_sized_array()) { terms.push_back(_context.ge(_context.SizedArray.size(variable), zero)); }
    }
    auto guard = terms.size() == 1 ? terms.front() : _context.And(std::move(terms));
    return _abstract(_context.simplify(guard), variables, false);
  }

  AbstractDomain::Value ApronDomain::_abstract(const tf::Expr &formula, const Variables &variables,
                                               bool negative) const {
    std::vector<Implementation::Constraint> atoms;
    std::vector<Value> disjunctions;
    std::vector<std::pair<tf::Expr, bool>> pending{{formula, negative}};
    while(!pending.empty()) {
      auto [term, negated] = pending.back();
      pending.pop_back();
      if(term->sy_equals(negated ? _context.Bool.True() : _context.Bool.False())) return bottom(variables);
      auto application = std::dynamic_pointer_cast<tf::OpAppExpr>(term);
      if(!application) continue;
      const auto &args = application->arguments();
      auto op = application->$operator();
      const auto &boolean = _context.Bool.operators;
      if(op == boolean.Not.get()) {
        pending.emplace_back(args.front(), !negated);
        continue;
      }
      if(op == boolean.And.get() || op == boolean.Or.get() || op == boolean.implies.get()) {
        bool implication = op == boolean.implies.get();
        bool conjunction = (op == boolean.And.get()) != negated;
        Value joined;
        if(!conjunction) joined = bottom(variables);
        for(std::size_t i = 0; i < args.size(); ++i) {
          bool invert = negated != (implication && i == 0);
          if(conjunction) {
            pending.emplace_back(args[i], invert);
          } else {
            auto part = _abstract(args[i], variables, invert);
            joined = join(*joined, *part);
          }
        }
        if(joined) disjunctions.push_back(std::move(joined));
        continue;
      }
      if(args.size() != 2) continue;
      bool equality = op == boolean.eq.get() || op == boolean.distinct.get();
      const auto &integer = _context.Int.operators;
      if(equality) {
        if((op == boolean.distinct.get()) != negated) {
          // Distinct arrays can have equal lengths. Integer disequality
          // can be represented as the union of two strict inequalities.
          if(args[0]->sort()->is_int()) {
            auto left = _abstract(_context.lt(args[0], args[1]), variables, false);
            auto right = _abstract(_context.gt(args[0], args[1]), variables, false);
            disjunctions.push_back(join(*left, *right));
          }
          continue;
        }
      } else if(op != integer.le.get() && op != integer.lt.get() && op != integer.ge.get() && op != integer.gt.get()) {
        continue;
      }
      const bool arrays = equality && args[0]->sort()->is_sized_array();
      auto left = arrays ? _length(args[0], variables) : _linear(args[0], variables);
      auto right = arrays ? _length(args[1], variables) : _linear(args[1], variables);
      if(!left || !right) continue;
      left->add(*right, -1);
      if(!equality) {
        if((op == integer.lt.get() || op == integer.le.get()) != negated) left->scale(-1);
        if((op == integer.lt.get() || op == integer.gt.get()) != negated) left->constant -= 1;
      }
      atoms.push_back({std::move(*left), equality ? AP_CONS_EQ : AP_CONS_SUPEQ});
    }
    auto result = _implementation->conjunction(atoms, variables);
    for(const auto &part: disjunctions) result = meet(*result, *part);
    return result;
  }

  AbstractDomain::Value ApronDomain::meet(const AbstractValue &left, const AbstractValue &right) const {
    auto &impl = *_implementation;
    return impl.take(ap_abstract1_meet(impl.manager, false, impl.get(left), impl.get(right)));
  }

  AbstractDomain::Value ApronDomain::join(const AbstractValue &left, const AbstractValue &right) const {
    auto &impl = *_implementation;
    return impl.take(ap_abstract1_join(impl.manager, false, impl.get(left), impl.get(right)));
  }

  AbstractDomain::Value ApronDomain::widen(const AbstractValue &previous, const AbstractValue &next) const {
    auto &impl = *_implementation;
    return impl.take(ap_abstract1_widening(impl.manager, impl.get(previous), impl.get(next)));
  }

  bool ApronDomain::leq(const AbstractValue &left, const AbstractValue &right) const {
    auto &impl = *_implementation;
    auto result = ap_abstract1_is_leq(impl.manager, impl.get(left), impl.get(right));
    impl.check();
    return result;
  }

  AbstractDomain::Value ApronDomain::rename(const AbstractValue &value, const Renaming &renaming) const {
    auto &impl = *_implementation;
    auto source = impl.get(value);
    std::vector<ap_var_t> from;
    std::vector<ap_var_t> to;
    for(const auto &[left, right]: renaming) {
      if(!left->sort()->is_int() && !left->sort()->is_sized_array()) { continue; }
      auto variable = impl.name(left);
      if(ap_environment_dim_of_var(source->env, variable) == AP_DIM_MAX) { continue; }
      from.push_back(variable);
      to.push_back(impl.name(right));
    }
    if(from.empty()) { return impl.take(ap_abstract1_copy(impl.manager, source)); }
    return impl.take(ap_abstract1_rename_array(impl.manager, false, source, from.data(), to.data(), from.size()));
  }

  AbstractDomain::Value ApronDomain::project(const AbstractValue &value, const Variables &variables) const {
    auto &impl = *_implementation;
    auto env = impl.environment(variables);
    return impl.take(ap_abstract1_change_environment(impl.manager, false, impl.get(value), env.get(), false));
  }

  AbstractDomain::Formula ApronDomain::to_formula(const AbstractValue &value) const {
    auto &impl = *_implementation;
    auto state = impl.get(value);
    if(is_bottom(value)) { return {_context.Bool.False(), true}; }
    Constraints constraints(ap_abstract1_to_lincons_array(impl.manager, state));
    impl.check();
    // Preserve the native conversion guarantee, then weaken it if any constraint
    // cannot be represented below. A partial export still supplies candidates.
    bool exact = impl.manager->result.flag_exact;
    if(!exact) {
      // Some native conversion flags are conservative. Reabstracting
      // overapproximates the exported constraints, so checking for
      // inclusion in the original state establishes lossless export.
      auto reconstructed = impl.take(ap_abstract1_of_lincons_array(impl.manager, state->env, &constraints.value));
      exact = leq(*reconstructed, value);
    }
    std::vector<tf::Expr> formulas;
    for(std::size_t i = 0; i < ap_lincons1_array_size(&constraints.value); ++i) {
      auto constraint = ap_lincons1_array_get(&constraints.value, i);
      if(constraint.lincons0.constyp == AP_CONS_EQMOD) {
        exact = false;
        continue;
      }
      auto expression = constraint.lincons0.linexpr0;
      std::vector<mpq_class> coefficients;
      bool supported = true;
      mpz_class denominator = 1;
      for(std::size_t dimension = 0; dimension <= state->env->intdim; ++dimension) {
        auto native = dimension == state->env->intdim ? ap_linexpr0_cstref(expression)
                                                      : ap_linexpr0_coeffref(expression, dimension);
        auto coefficient = _coefficient(native);
        if(!coefficient) {
          supported = false;
          break;
        }
        coefficients.push_back(*coefficient);
        mpz_class divisor = coefficient->get_den();
        mpz_lcm(denominator.get_mpz_t(), denominator.get_mpz_t(), divisor.get_mpz_t());
      }
      if(!supported) {
        exact = false;
        continue;
      }
      std::vector<tf::Expr> terms;
      for(std::size_t dimension = 0; dimension < coefficients.size(); ++dimension) {
        mpq_class scaled = coefficients.at(dimension) * denominator;
        if(scaled == 0) { continue; }
        auto integer = _context.Int.value(scaled.get_num().get_str())->expr();
        if(dimension == state->env->intdim) {
          terms.push_back(integer);
        } else {
          auto variable = static_cast<const char *>(ap_environment_var_of_dim(state->env, dimension));
          auto term = impl.expressions.at(variable);
          if(term->sort()->is_sized_array()) { term = _context.SizedArray.size(term); }
          terms.push_back(_context.mul(integer, std::move(term)));
        }
      }
      auto zero = _context.Int.value("0")->expr();
      auto sum = terms.empty()       ? zero
                 : terms.size() == 1 ? terms.front()
                                     : _context.apply(*_context.Int.operators.add, terms);
      switch(constraint.lincons0.constyp) {
        case AP_CONS_EQ:
          formulas.push_back(_context.eq(sum, zero));
          break;
        case AP_CONS_SUPEQ:
          formulas.push_back(_context.ge(sum, zero));
          break;
        case AP_CONS_SUP:
          formulas.push_back(_context.gt(sum, zero));
          break;
        case AP_CONS_DISEQ:
          formulas.push_back(_context.distinct(sum, zero));
          break;
        default:
          exact = false;
          break;
      }
    }
    return {formulas.empty() ? _context.Bool.True() : _context.eval(_context.And(std::move(formulas))), exact};
  }

} // namespace tapis::analysis::absint
