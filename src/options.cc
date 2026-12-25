//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/options.hh"

#include <charconv>
#include <stdexcept>
#include <string_view>

namespace tapis {

  namespace {

    std::set<AttributeDomain> domains(std::string_view input) {
      using Domain = AttributeDomain;
      std::set<Domain> result;
      while(true) {
        auto end = input.find('+');
        auto token = input.substr(0, end);
        if(token == "empty" || token == "emp") result.insert(Domain::Empty);
        else if(token == "int.eq" || token == "eq")
          result.insert(Domain::Equality);
        else if(token == "int.le" || token == "ub")
          result.insert(Domain::UpperBound);
        else if(token == "int.lt" || token == "sub")
          result.insert(Domain::StrictUpperBound);
        else if(token == "int.interval" || token == "int")
          result.insert(Domain::Interval);
        else if(token == "int.diff" || token == "db")
          result.insert(Domain::DifferenceBound);
        else if(token == "int.same-sign")
          result.insert(Domain::SameSignBound);
        else if(token == "int.dbm")
          result.insert({Domain::Interval, Domain::DifferenceBound});
        else if(token == "int.oct")
          result.insert({Domain::Interval, Domain::Octagon});
        else if(token == "oct")
          result.insert(Domain::Octagon);
        else if(token == "int.octh" || token == "octh")
          result.insert(Domain::Octahedron);
        else if(token == "int.poly" || token == "poly")
          result.insert(Domain::Polyhedra);
        else if(token == "int.kmod0" || token == "kmod0")
          result.insert(Domain::Kmod0);
        else
          throw std::invalid_argument("Unknown attribute domain " + std::string(token));
        if(end == std::string_view::npos) break;
        input.remove_prefix(end + 1);
      }

      // Tapis enumerates all four signed pairs together. Only int.oct also
      // includes unary intervals, whereas the original oct was pairwise.
      if(result.contains(Domain::SameSignBound) && result.contains(Domain::DifferenceBound)) {
        result.insert(Domain::Octagon);
      }
      if(result.contains(Domain::Octagon)) {
        result.erase(Domain::DifferenceBound);
        result.erase(Domain::SameSignBound);
      }
      return result;
    }

    template<typename Integer>
    void number(std::string_view text, Integer &value) {
      const auto end = text.data() + text.size();
      auto [position, error] = std::from_chars(text.data(), end, value);
      if(error != std::errc{} || position != end) {
        throw std::invalid_argument("Invalid nonnegative integer " + std::string(text));
      }
    }

  } // namespace

  //*-- Options
  bool Options::parse(int argc, char *argv[]) {
    const std::pair<std::string_view, bool *> switches[] = {
            {"preprocessing.predicate-pruning", &preprocessing.predicate_pruning},
            {"preprocessing.predicate-argument-slicing", &preprocessing.predicate_argument_slicing},
            {"preprocessing.predicate-argument-merging", &preprocessing.predicate_argument_merging},
            {"preprocessing.invariant-strengthening", &preprocessing.invariant_strengthening},
            {"preprocessing.shared-predicate-factoring", &preprocessing.shared_predicate_factoring},
            {"preprocessing.acyclic-predicate-elimination", &preprocessing.acyclic_predicate_elimination},
            {"preprocessing.boolean-relations", &preprocessing.boolean_relations},
            {"analysis.boolean-correspondence", &analysis.boolean_correspondence},
            {"analysis.absint", &absint.perform},
            {"absint.perform", &absint.perform},
            {"absint.early-check", &absint.early_check},
            {"ice.teacher.multiple_cex", &ice.teacher.multiple_counterexamples},
            {"ice.learner.attr_from_spec", &ice.learner.attr_from_spec},
            {"ice.learner.attr_from_program", &ice.learner.attr_from_program},
            {"ice.learner.mix_data_indexes", &ice.learner.mix_data_indexes},
            {"qdt.bounded_data_values", &ice.qdt.bounded_data_values},
            {"qdt.eq_classes_attr_vars", &ice.qdt.eliminate_equalities},
            {"diagramization.equality", &ice.qdt.eliminate_equalities},
            {"qdt.abstract-summary-input-arrays", &ice.qdt.abstract_summary_input_arrays},
            {"sanity-check", &sanity_check},
            {"print-invs", &print_invs},
            {"stats", &output.statistics},
            {"trace-passes", &trace_passes}};
    for(int i = 1; i < argc; ++i) {
      std::string_view argument(argv[i]);
      if(!argument.starts_with("--")) {
        path = argument;
        continue;
      }
      argument.remove_prefix(2);
      bool enabled = !argument.starts_with("no-");
      if(!enabled) argument.remove_prefix(3);
      bool found = false;
      for(auto [name, flag]: switches) {
        if(argument == name) {
          *flag = enabled;
          found = true;
          break;
        }
      }
      if(found) continue;
      if(!enabled) return false;

      // Preserve the original two-argument syntax and accept --name=value.
      auto delimiter = argument.find('=');
      auto name = argument.substr(0, delimiter);
      if(delimiter == std::string_view::npos && ++i == argc) return false;
      auto value = delimiter == std::string_view::npos ? std::string_view(argv[i]) : argument.substr(delimiter + 1);
      if(name == "engine") {
        if(value == "qdt") mode = Mode::verify;
        else if(value == "c2smt2")
          mode = Mode::c_to_smtlib;
        else if(value == "info")
          mode = Mode::problem_info;
        else
          return false;
      } else if(name == "absint-domain" || name == "analysis.absint-domain") {
        if(value == "box") absint.domain = AbsIntDomain::Box;
        else if(value == "oct")
          absint.domain = AbsIntDomain::Octagon;
        else if(value == "polka")
          absint.domain = AbsIntDomain::Polka;
        else if(value == "bool")
          absint.domain = AbsIntDomain::Bool;
        else
          return false;
      } else if(name == "analysis.absint-iterations") {
        number(value, absint.iterations);
      } else if(name == "analysis.absint-timeout") {
        number(value, absint.timeout_ms);
      } else if(name == "analysis.boolean-correspondence-budget") {
        number(value, analysis.boolean_correspondence_budget_ms);
      } else if(name == "analysis.boolean-correspondence-timeout") {
        number(value, analysis.boolean_correspondence_timeout_ms);
      } else if(name == "preprocessing.boolean-relations-budget") {
        number(value, preprocessing.boolean_relations_budget_ms);
      } else if(name == "preprocessing.boolean-relations-timeout") {
        number(value, preprocessing.boolean_relations_timeout_ms);
      } else if(name == "preprocessing.acyclic-predicate-elimination-qe-timeout") {
        number(value, preprocessing.acyclic_predicate_elimination_qe_timeout_ms);
      } else if(name == "ice.learner.enumerator.domains") {
        ice.learner.index_domains = ice.learner.data_domains = domains(value);
      } else if(name == "ice.learner.index_domains") {
        ice.learner.index_domains = domains(value);
      } else if(name == "ice.learner.data_domains") {
        ice.learner.data_domains = domains(value);
      } else if(name == "aggregation") {
        ice.qdt.aggregation = aggregation::Plan::parse(value);
      } else if(name == "qdt.aggregators") {
        number(value, ice.qdt.aggregators);
      } else if(name == "qdt.aggregation-scope") {
        if(value == "inner") ice.qdt.outer_aggregation = false;
        else if(value == "outer")
          ice.qdt.outer_aggregation = true;
        else
          throw std::invalid_argument("Expected inner or outer for --qdt.aggregation-scope");
      } else if(name == "qdt.quantifiers") {
        number(value, ice.qdt.quantifier_numbers);
      } else if(name == "quantification" || name == "qdt.quantification") {
        if(name == "qdt.quantification" && value == "f") { value = "forall"; }
        if(name == "qdt.quantification" && value == "e") { value = "exists"; }
        ice.qdt.quantification = QuantificationPlan::parse(value);
      } else {
        return false;
      }
    }
    return !path.empty();
  }

  //*-- get_options()
  Options &get_options() {
    static Options options;
    return options;
  }

} // namespace tapis
