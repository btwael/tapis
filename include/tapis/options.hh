//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <cstddef>
#include <set>
#include <string>
#include "tapis/aggregation/plan.hh"
#include "tapis/quantification_plan.hh"

namespace tapis {

  //*-- Mode
  enum class Mode { verify, c_to_smtlib, problem_info };

  //*-- AbsIntDomain
  enum class AbsIntDomain { Box, Octagon, Polka, Bool };

  //*-- AttributeDomain
  enum class AttributeDomain {
    Empty,            // empty
    Equality,         // int.eq
    UpperBound,       // int.le
    StrictUpperBound, // int.lt
    Interval,         // int.interval
    DifferenceBound,  // int.diff
    Octagon,          // int.diff + int.same-sign
    Octahedron,       // int.octh
    Polyhedra,        // int.poly
    Kmod0,            // int.kmod0
    SameSignBound,    // int.same-sign
  };

  //*-- OutputMode
  enum class OutputMode { Default };

  //*-- Options
  class Options {
    struct AnalysisOptions {
      bool boolean_correspondence = true;
      unsigned boolean_correspondence_timeout_ms = 50;
      unsigned boolean_correspondence_budget_ms = 1000;
    };

    struct PreprocessingOptions {
      bool predicate_pruning = true;
      bool predicate_argument_slicing = true;
      bool predicate_argument_merging = true;
      bool shared_predicate_factoring = false;
      bool acyclic_predicate_elimination = true;
      bool invariant_strengthening = true;
      bool boolean_relations = true;
      unsigned boolean_relations_timeout_ms = 20;
      unsigned boolean_relations_budget_ms = 1000;
      unsigned acyclic_predicate_elimination_qe_timeout_ms = 1000;
    };

    class AbsIntOptions {
    public:
      bool perform = true; // perform abstract interpretation pre-analysis
      std::size_t iterations = 0;
      unsigned timeout_ms = 1000;
      bool early_check = true;
      AbsIntDomain domain = AbsIntDomain::Octagon;
    };

    class ICEOptions {
      class ICETeacherOptions {
      public:
        bool multiple_counterexamples = false;
      };

      class ICELearnerOptions {
      public:
        std::set<AttributeDomain> index_domains = {AttributeDomain::Interval, AttributeDomain::DifferenceBound};
        std::set<AttributeDomain> data_domains = {AttributeDomain::Interval, AttributeDomain::DifferenceBound};
        bool attr_from_spec = true;
        bool attr_from_program = true;
        bool mix_data_indexes = false;
      };

      class QDTOptions {
      public:
        aggregation::Plan aggregation;
        unsigned long aggregators = 1;
        bool outer_aggregation = false;
        QuantificationPlan quantification;
        unsigned long quantifier_numbers = 1;
        bool bounded_data_values = true;
        bool eliminate_equalities = true;
        bool abstract_summary_input_arrays = true;
      };

    public:
      ICETeacherOptions teacher;
      ICELearnerOptions learner;
      QDTOptions qdt;
    };

    class OutputOptions {
    public:
      OutputMode mode = OutputMode::Default;
      bool statistics = false; // print statistics
    };

  public:
    AnalysisOptions analysis;
    PreprocessingOptions preprocessing;
    AbsIntOptions absint;
    ICEOptions ice;
    OutputOptions output;

    Mode mode = Mode::verify;
    bool chc_quantify_for_assert = true;
    bool sanity_check = false;
    bool trace_passes = false;
    bool print_invs = false;
    std::string path;

    //*- methods

    bool parse(int argc, char *argv[]);
  };

  //*-- get_options()
  Options &get_options();

} // namespace tapis
