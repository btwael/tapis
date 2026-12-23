//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/ai/ai.hh"

#include <algorithm>
#include <charconv>
#include <optional>
#include "hcvc/logic/not_eliminator.hh"
#include "tapis/engines/outputs.hh"

namespace tapis::ai {

  AbstractInterpreter::AbstractInterpreter(hcvc::Module *module, const std::set<hcvc::Weakness> &weaknesses)
      : _module(module) {
    _clauses = module->hypergraph().get_clauses(weaknesses);
    auto clauses = _clauses.to_set();
    for(auto clause: clauses) {
      for(const auto &app: clause->antecedent_preds()) {
        auto casted = std::dynamic_pointer_cast<hcvc::PredicateApplication>(app);
        _predicates.insert(casted->predicate());
      }
      if(clause->consequent()) {
        auto casted = std::dynamic_pointer_cast<hcvc::PredicateApplication>(*clause->consequent());
        _predicates.insert(casted->predicate());
      }
    }
  }

  bool tracked_parameter(const hcvc::Predicate *predicate, std::size_t position) {
    return predicate->parameters().at(position)->type()->is_int() &&
           is_index_candidate(get_outputs().buckets.at(predicate).at(position));
  }

  bool is_scalar(const std::vector<long> &vec) {
    for(unsigned long i = 0; i < vec.size() - 1; i++) {
      if(vec[i] != 0) {
        return false;
      }
    }
    return true;
  }

  std::vector<long> term_to_vector(const hcvc::Expr &term, const std::vector<std::string> &int_dims) {
    if(!term->type()->is_int()) {
      return {};
    }
    if(term->kind() == hcvc::TermKind::Constant) {
      auto cnst = std::dynamic_pointer_cast<hcvc::Constant>(term);
      auto position = std::find(int_dims.begin(), int_dims.end(), cnst->name());
      if(position == int_dims.end()) {
        return {};
      }
      std::vector<long> vec(int_dims.size() + 1, 0);
      vec[position - int_dims.begin()] = 1;
      return vec;
    } else if(term->kind() == hcvc::TermKind::IntegerLiteral) {
      const auto &value = std::dynamic_pointer_cast<hcvc::IntegerLiteral>(term)->value();
      std::vector<long> vec(int_dims.size() + 1, 0);
      auto end = value.data() + value.size();
      auto parsed = std::from_chars(value.data(), end, vec.back());
      if(parsed.ec != std::errc() || parsed.ptr != end) {
        return {};
      }
      return vec;
    } else if(term->kind() == hcvc::TermKind::OpApp) {
      auto app = std::dynamic_pointer_cast<hcvc::OperatorApplication>(term);
      auto func = app->operat0r()->name();
      if(app->arguments().empty() || (func != "+" && func != "-" && func != "*")) {
        return {};
      }
      std::vector<std::vector<long>> args;
      for(const auto &arg: app->arguments()) {
        args.push_back(term_to_vector(arg, int_dims));
        if(args.back().empty()) {
          return {};
        }
      }
      std::vector<long> res(args[0]);
      if(func == "+") {
        for(unsigned long i = 1; i < args.size(); i++) {
          for(unsigned long j = 0; j < res.size(); j++) {
            res[j] += args[i][j];
          }
        }
      } else if(func == "-") {
        if(args.size() == 1) {
          for(long &re: res) {
            re = -re;
          }
        } else {
          for(unsigned long i = 1; i < args.size(); i++) {
            for(unsigned long j = 0; j < res.size(); j++) {
              res[j] -= args[i][j];
            }
          }
        }
      } else if(func == "*") {
        for(unsigned long i = 1; i < args.size(); i++) {
          if(!is_scalar(args[i])) {
            if(!is_scalar(res)) {
              return {};
            }
            res.swap(args[i]);
          }
          for(auto &coefficient: res) {
            coefficient *= args[i].back();
          }
        }
      }
      return res;
    }
    return {};
  }

  std::optional<apron::lincons1> abstract_formula(const hcvc::Expr &atom, apron::environment &environment) {
    auto app = std::dynamic_pointer_cast<hcvc::OperatorApplication>(atom);
    if(!app.get() || app->arguments().size() != 2) {
      return std::nullopt;
    }
    const auto &name = app->operat0r()->name();
    if(name != "=" && name != "<" && name != "<=" && name != ">" && name != ">=") {
      return std::nullopt;
    }
    std::vector<std::string> vars;
    for(const auto &var: environment.get_vars()) {
      vars.push_back(var);
    }
    // create the abstract of the atom
    auto res = term_to_vector(app->arguments()[0], vars);
    auto res_r = term_to_vector(app->arguments()[1], vars);
    if(res.empty() || res_r.empty()) {
      return std::nullopt;
    }
    for(unsigned long j = 0; j < res.size(); j++) {
      res[j] -= res_r[j];
    }
    // create apron_expr
    ap_constyp_t cty = AP_CONS_EQ;
    if(app->operat0r()->name() == "<") {
      cty = AP_CONS_SUP;
      for(long &re: res) {
        re = -re;
      }
    } else if(app->operat0r()->name() == "<=") {
      cty = AP_CONS_SUPEQ;
      for(long &re: res) {
        re = -re;
      }
    } else if(app->operat0r()->name() == ">") {
      cty = AP_CONS_SUP;
    } else if(app->operat0r()->name() == ">=") {
      cty = AP_CONS_SUPEQ;
    }
    std::vector<apron::coeff> vec(environment.intdim(), 0);
    for(unsigned long j = 0; j < environment.intdim(); j++) {
      vec[j] = res[j];
    }
    apron::linexpr1 expr1(environment, apron::linexpr0(environment.intdim(), vec.data(), res.back(), AP_LINEXPR_SPARSE));
    //std::cout << atom << "= " << apron::lincons1(cty, expr1) << "\n";
    return apron::lincons1(cty, expr1);
  }

  std::shared_ptr<hcvc::IntegerLiteral>
  ap_scalar_to_hcvc_int(const apron::scalar &scalar, const hcvc::Variable *variable, hcvc::Context &context) {
    std::string raw;
    if(scalar.get_discr() == AP_SCALAR_DOUBLE) {
      raw = std::to_string((int) scalar.get_double());
    } else if(scalar.get_discr() == AP_SCALAR_MPQ) {
      raw = scalar.get_mpq().get_str();
    } else if(scalar.get_discr() == AP_SCALAR_MPFR) {
      std::cout << "IMPL-MISSING" << "\n";
      exit(10);
    }
    return std::make_shared<hcvc::IntegerLiteral>(raw, variable->type(), context);
  }

  hcvc::Expr
  ap_lincons_to_hcvc_term(const apron::lincons1 &lincons, const std::vector<hcvc::Variable *> &variables,
                          hcvc::Context &context) {
    auto linexpr = lincons.get_linexpr();
    auto ap_variables = lincons.get_environment().get_vars();
    std::vector<hcvc::Expr> args;
    const hcvc::Variable *typing_var = nullptr;
    for(auto &ap_variable: ap_variables) {
      const hcvc::Variable *variable = nullptr;
      for(auto var: variables) {
        if(var->name() == ap_variable) {
          variable = var;
          if(typing_var == nullptr) {
            typing_var = var;
          }
          break;
        }
      }
      auto coeff = ap_scalar_to_hcvc_int(linexpr[variable->name()].get_scalar(), variable, context);
      auto symbol = hcvc::VariableConstant::create(variable, 0, context);
      if(!(coeff->value() == "0")) {
        args.push_back(coeff * symbol);
      }
    }
    args.push_back(ap_scalar_to_hcvc_int(lincons.get_cst().get_scalar(), typing_var, context));
    auto expr = context.apply("+", args);
    if(lincons.get_constyp() == AP_CONS_EQ) {
      expr = (expr == hcvc::IntegerLiteral::get("0", typing_var->type(), context));
    } else if(lincons.get_constyp() == AP_CONS_SUPEQ) {
      expr = context.apply("<=", {hcvc::IntegerLiteral::get("0", typing_var->type(), context), expr});
    } else {
      std::cout << "IMPL-MISSING" << "\n";
      exit(10);
    }
    return expr;
  }

  apron::environment get_environment(const std::vector<hcvc::Expr> &phi, const std::set<std::string> &ignored) {
    std::vector<apron::var> int_dims;
    for(const auto &variable: hcvc::get_constants(phi)) {
      const auto &name = std::static_pointer_cast<hcvc::Constant>(variable)->name();
      if(variable->type()->is_int() && !ignored.count(name) &&
         std::find(int_dims.begin(), int_dims.end(), apron::var(name)) == int_dims.end()) {
        int_dims.emplace_back(name);
      }
    }
    return {int_dims, {}};
  }

  const hcvc::Clause *transform_clause(const hcvc::Clause *clause, std::set<std::string> &ignored) {
    std::vector<hcvc::Expr> antecedent_preds;
    std::vector<hcvc::Expr> phi = clause->phi();
    std::optional<hcvc::Expr> consequent = std::nullopt;
    std::set<std::string> tracked;
    unsigned long fresh = 0;
    auto transform = [&](const hcvc::Expr &expression) {
      auto app = std::static_pointer_cast<hcvc::PredicateApplication>(expression);
      std::vector<hcvc::Expr> new_args;
      for(std::size_t i = 0; i < app->arguments().size(); ++i) {
        const auto &arg = app->arguments()[i];
        if(!tracked_parameter(app->predicate(), i)) {
          // A data argument may be a compound expression over useful scalar temporaries.
          if(arg->type()->is_int() && arg->kind() == hcvc::TermKind::Constant) {
            ignored.insert(std::static_pointer_cast<hcvc::Constant>(arg)->name());
          }
          new_args.push_back(arg);
          continue;
        }
        for(const auto &constant: hcvc::get_constants(arg)) {
          tracked.insert(std::static_pointer_cast<hcvc::Constant>(constant)->name());
        }
        auto cnst = hcvc::Constant::create("..p" + std::to_string(fresh++), arg->type(), clause->context());
        phi.push_back(cnst == arg);
        new_args.push_back(cnst);
      }
      return std::make_shared<hcvc::PredicateApplication>(app->predicate(), new_args, clause->context());
    };
    for(const auto &antecedent: clause->antecedent_preds()) {
      antecedent_preds.push_back(transform(antecedent));
    }
    if(clause->consequent()) {
      consequent = transform(*clause->consequent());
    }
    // The same SSA constant can occur at tracked and untracked positions.
    for(const auto &name: tracked) {
      ignored.erase(name);
    }
    return new hcvc::Clause(antecedent_preds, phi, consequent, clause->context());
  }

  bool itere(unsigned long k,
             std::map<const hcvc::Predicate *, apron::abstract1> **invariants,
             const std::set<const hcvc::Clause *> &clauses,
             std::map<const hcvc::Predicate *, apron::environment> &environments,
             bool widen,
             bool fixpoint,
             apron::manager &manager) {
    auto updated_invariants = new std::map<const hcvc::Predicate *, apron::abstract1>((*invariants)->begin(),
                                                                                      (*invariants)->end());

    //std::cout << "---" << "\n";
    for(auto clause: clauses) {
      std::set<std::string> ignored;
      clause = transform_clause(clause, ignored);
      auto consequent = std::dynamic_pointer_cast<hcvc::PredicateApplication>(*clause->consequent());
      auto predicate = consequent->predicate();
      auto environment = get_environment(clause->phi(), ignored);
      // deal with the phi part
      std::vector<apron::lincons1> ap_constraints_vect;
      std::vector<hcvc::Expr> phi;
      for(const auto &el: clause->phi()) {
        if(el->kind() == hcvc::TermKind::OpApp &&
           std::dynamic_pointer_cast<hcvc::OperatorApplication>(el)->operat0r()->name() == "and") {
          auto a = std::dynamic_pointer_cast<hcvc::OperatorApplication>(el);
          for(auto suba: a->arguments()) {
            phi.push_back(suba);
          }
        } else {
          phi.push_back(el);
        }
      }
      for(const auto &atom: phi) {
        if(atom->kind() == hcvc::TermKind::QuantifiedFormula || atom->kind() == hcvc::TermKind::BooleanLiteral) {
          continue;
        }
        auto constants = hcvc::get_constants(atom);
        if(std::any_of(constants.begin(), constants.end(), [](const hcvc::Expr &term) {
          return !term->type()->is_int();
        })) {
          continue;
        }
        hcvc::NotEliminator ne;
        if(auto constraint = abstract_formula(ne.eliminate(atom), environment)) {
          ap_constraints_vect.push_back(*constraint);
        }
      }
      apron::lincons1_array ap_constraints(environment, ap_constraints_vect.size());
      for(unsigned long i = 0, lengthi = ap_constraints_vect.size(); i < lengthi; i++) {
        ap_constraints.set(i, ap_constraints_vect[i]);
      }
      apron::abstract1 result(manager, ap_constraints);
      // deal with the antecedent predicates part
      for(const auto &app: clause->antecedent_preds()) {
        auto pred_app = std::dynamic_pointer_cast<hcvc::PredicateApplication>(app);
        std::vector<apron::var> old_names;
        std::vector<apron::var> new_names;
        unsigned long i = 0;
        for(const auto &arg: pred_app->arguments()) {
          if(!tracked_parameter(pred_app->predicate(), i)) {
            i++;
            continue;
          }
          old_names.emplace_back(pred_app->predicate()->parameters()[i]->name());
          new_names.emplace_back(std::dynamic_pointer_cast<hcvc::Constant>(arg)->name());
          //std::cout << pred_app->predicate()->parameters()[i]->name() << " - " << arg << "\n";
          i++;
        }
        auto known = updated_invariants->at(pred_app->predicate());
        if(!old_names.empty()) {
          known.rename(manager, old_names, new_names);
        }
        known.change_environment(manager, environment, false);
        apron::meet(manager, result, result, known);
      }
      std::vector<apron::var> old_names;
      std::vector<apron::var> new_names;
      unsigned long i = 0;
      //std::cout << result << "\n";
      for(const auto &arg: consequent->arguments()) {
        if(!tracked_parameter(predicate, i)) {
          i++;
          continue;
        }
        //std::cout << "map: " << arg << " to " << predicate->parameters()[i]->name() << "\n";
        old_names.emplace_back(std::dynamic_pointer_cast<hcvc::Constant>(arg)->name());
        new_names.emplace_back(predicate->parameters()[i]->name());
        i++;
      }
      apron::abstract1 joined(manager, environments[predicate], apron::top());
      // Project out clause-local dimensions before restoring the formal parameter names.
      result.change_environment(manager, apron::environment(old_names, {}), false);
      if(!old_names.empty()) {
        result.rename(manager, old_names, new_names);
      }
      apron::join(manager, joined, updated_invariants->at(predicate), result);
      updated_invariants->insert_or_assign(predicate, joined);
      delete clause;
    }
    if(widen) {
      for(const auto &[predicate, abs]: *updated_invariants) {
        apron::abstract1 widened(manager, environments[predicate], apron::top());
        apron::widening(manager, widened, (*invariants)->at(predicate), abs);
        updated_invariants->insert_or_assign(predicate, widened);
      }
    }
    bool is_fixpoint = true;
    if(fixpoint) {
      for(const auto &[predicate, abs]: *updated_invariants) {
        if(!abs.is_leq(manager, (*invariants)->at(predicate))) {
          is_fixpoint = false;
          break;
        }
      }
    } else {
      is_fixpoint = false;
    }

    delete *invariants;
    *invariants = updated_invariants;
    return is_fixpoint;
  }

  std::map<const hcvc::Predicate *, hcvc::Expr> AbstractInterpreter::analyze(apron::manager &manager) {
    std::map<const hcvc::Predicate *, apron::environment> environments;
    for(const auto &predicate: _predicates) {
      std::vector<apron::var> int_dims(0, "d");
      std::vector<apron::var> real_dims(0, "d");
      for(std::size_t i = 0; i < predicate->parameters().size(); ++i) {
        if(tracked_parameter(predicate, i)) {
          int_dims.emplace_back(predicate->parameters()[i]->name());
        }
      }
      auto environment = apron::environment(int_dims, real_dims);
      environments.emplace(predicate, environment);
    }
    auto invariants = new std::map<const hcvc::Predicate *, apron::abstract1>();
    for(const auto &predicate: _predicates) {
      apron::abstract1 abstract(manager, environments[predicate], apron::bottom());
      invariants->emplace(predicate, abstract);
    }
    itere(0, &invariants, _clauses.init_clauses(), environments, false, false, manager);
    _converged = false;
    unsigned long k = 1, max_k = _clauses.to_set().size() * 2;
    while(k < max_k) {
      if(itere(k, &invariants, _clauses.induction_clauses(), environments, k >= std::min(2 * max_k / 3, 2 * max_k / 3),
               k >= std::min(2 * max_k / 3, 2 * max_k / 3), manager)) {
        _converged = true;
        break;
      }
      k++;
    }
    std::map<const hcvc::Predicate *, hcvc::Expr> results;
    for(auto &[predicate, abs]: *invariants) {
      hcvc::Expr f = _module->context().get_true();
      if(!abs.is_bottom(manager)) {
        auto lincons_array = abs.to_lincons_array(manager);
        for(unsigned long i = 0, length = lincons_array.size(); i < length; i++) {
          f = f && ap_lincons_to_hcvc_term(lincons_array.get(i), predicate->parameters(), _module->context());
        }
      } else {
        f = _module->context().get_false();
      }
      results.emplace(predicate, f);
#ifndef NDEBUG
      std::cout << "ai " << predicate->name() << ": " << abs << "\n";
#endif
    }
    delete invariants;
    return results;
  }

}
