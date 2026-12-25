//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/driver.hh"

#include <iostream>
#include "tapis/analysis/absint/interpreter.hh"
#include "tapis/analysis/boolean_correspondence.hh"
#include "tapis/analysis/buckets.hh"
#include "tapis/fe/c/frontend.hh"
#include "tapis/fe/smtlib/frontend.hh"
#include "tapis/io/smtlib.hh"
#include "tapis/preprocessing/acyclic_predicate_elimination.hh"
#include "tapis/preprocessing/boolean_relations.hh"
#include "tapis/preprocessing/invariant_strengthening.hh"
#include "tapis/preprocessing/predicate_argument_merging.hh"
#include "tapis/preprocessing/predicate_argument_slicing.hh"
#include "tapis/preprocessing/predicate_pruning.hh"
#include "tapis/preprocessing/shared_predicate_factoring.hh"
#include "tapis/qdt/learner.hh"
#include "tapis/quantifier.hh"
#include "tapis/statistics.hh"
#include "tapis/tapis.hh"
#include "tapis/validation.hh"

namespace tapis {

  namespace {

    Problem read_problem(termface::core::Context &context, const Options &options) {
      if(options.path.ends_with(".smt2") || options.path.ends_with(".smtlib")) {
        return fe::smtlib::parse_file(context, options.path);
      }

      fe::c::Options frontend;
      frontend.quantify_for_assert = options.chc_quantify_for_assert;
      auto input = fe::c::compile_file(context, options.path, frontend);
      // Export the same domain constraints that the C verifier assumes.
      // SMT-LIB Int alone cannot carry unsignedness across this boundary.
      return fe::c::with_domain_constraints(input);
    }

  } // namespace

  //*-- Driver
  std::optional<Solution> Driver::preprocess(ProblemPipeline &pipeline) const {
    const auto &options = get_options();
    const auto &passes = options.preprocessing;
    const auto &problem = pipeline.problem();
    auto slice = [&] {
      if(passes.predicate_argument_slicing) {
        pipeline.transform(std::make_unique<preprocessing::PredicateArgumentSlicing>(), "predicate-argument-slicing");
      }
    };
    auto strengthen = [&] {
      const auto &analysis = problem.preanalysis();
      if(!passes.invariant_strengthening || !analysis || !analysis->certified || analysis->strengthened) return;
      pipeline.transform(std::make_unique<preprocessing::InvariantStrengthening>(), "invariant-strengthening");
      if(passes.predicate_argument_merging) {
        pipeline.transform(std::make_unique<preprocessing::PredicateArgumentMerging>(), "predicate-argument-merging");
      }
    };

    slice();
    if(passes.shared_predicate_factoring) {
      pipeline.transform(std::make_unique<preprocessing::SharedPredicateFactoring>(), "shared-predicate-factoring");
    }
    if(options.analysis.boolean_correspondence) {
      pipeline.analyze(analysis::BooleanCorrespondence(), "boolean-correspondence");
      if(problem.preanalysis()) {
        strengthen();
        if(passes.invariant_strengthening && passes.predicate_argument_merging) slice();
      }
    }

    if(options.absint.perform) {
      // APRON tracks index candidates. Recompute the final roles after the
      // last signature change so the enumerator sees the reduced problem.
      pipeline.analyze(analysis::BucketAnalysis(), "buckets-before-absint");
      pipeline.analyze(analysis::absint::AbstractInterpreter(options.absint.domain), "absint");
    }
    const auto &analysis = problem.preanalysis();
    if(options.mode == Mode::verify && options.absint.early_check && analysis && analysis->certified &&
       validate_solution(problem, analysis->invariants, options.absint.timeout_ms, true) == Validation::valid) {
      if(options.trace_passes) std::cerr << "Certified invariants discharge all queries\n";
      return analysis->invariants;
    }

    strengthen();
    if(passes.boolean_relations) {
      pipeline.transform(std::make_unique<preprocessing::BooleanRelations>(), "boolean-relations");
    }
    if(passes.acyclic_predicate_elimination) {
      pipeline.transform(std::make_unique<preprocessing::AcyclicPredicateElimination>(),
                         "acyclic-predicate-elimination");
    }
    pipeline.analyze(analysis::BucketAnalysis(), "buckets");
    return std::nullopt;
  }

  VerificationResult Driver::verify(ProblemPipeline &pipeline) const {
    auto early = preprocess(pipeline);
    print_passes(pipeline);
    const auto &problem = pipeline.problem();
    VerificationResult result;
    if(early) {
      result = std::move(*early);
    } else if(problem.predicates().empty()) {
      // A predicate-free problem consists only of theory queries.
      auto status = validate_solution(problem, {}, 0);
      if(status == Validation::invalid) return Unsafe{};
      if(status == Validation::unknown) return Unknown{};
      result = Solution{};
    } else {
      result = Tapis(problem).verify();
    }

    if(auto reduced = std::get_if<Solution>(&result)) {
      auto solution = pipeline.lift(std::move(*reduced));
      if(!get_options().sanity_check) return solution;

      auto status = validate_solution(pipeline.source_problem(), solution, 0);
      if(status != Validation::valid) {
        std::cerr << (status == Validation::unknown ? "Solution validation was inconclusive\n"
                                                    : "Lifted solution failed validation\n");
        return Unknown{};
      }
      if(get_options().trace_passes) std::cerr << "Validated the original clauses\n";
      return solution;
    }
    return result;
  }

  void Driver::print_passes(const ProblemPipeline &pipeline) const {
    if(!get_options().trace_passes) return;
    for(const auto &pass: pipeline.executions()) {
      std::cerr << pass.name << "  " << pass.predicates << " predicates, " << pass.arguments << " arguments, "
                << pass.assertions << " clauses, " << pass.seconds * 1000 << " ms\n";
    }
  }

  int Driver::run() {
    const auto &options = get_options();
    get_statistics() = Statistics{};
    termface::core::Context context;
    auto input = read_problem(context, options);
    options.ice.qdt.aggregation.validate(input);
    ProblemPipeline pipeline(std::move(input));
    if(options.preprocessing.predicate_pruning) {
      pipeline.transform(std::make_unique<preprocessing::PredicatePruning>(), "predicate-pruning");
    }

    const auto &problem = pipeline.problem();
    if(options.mode == Mode::c_to_smtlib) {
      write_smtlib(problem, std::cout);
      print_passes(pipeline);
      return 0;
    }
    if(options.mode == Mode::problem_info) {
      preprocess(pipeline);
      pipeline.analyze(ProblemAnalysis(), "chc");
      print_problem_info(problem, std::cout);
      if(options.output.statistics) {
        QuantifierManager manager(problem, options.ice.qdt.quantifier_numbers);
        qdt::print_learning_views(std::cout, manager);
      }
      print_passes(pipeline);
      return 0;
    }

    auto result = verify(pipeline);
    if(options.output.statistics) {
      const auto &stats = get_statistics();
      std::cerr << "ICE iterations " << stats.ice.iterations << "\nTeacher SMT queries " << stats.smt.queries
                << "\nConcrete datapoints " << stats.ice.datapoints << "\nCounterexamples " << stats.ice.counterexamples
                << "\n";
    }
    if(auto solution = std::get_if<Solution>(&result)) {
      if(options.print_invs) {
        for(const auto &predicate: pipeline.source_problem().predicates()) {
          std::cout << predicate.name() << ": " << context.to_string(solution->at(predicate.symbol())) << "\n";
        }
      }
      std::cout << "SAFE\n";
    } else {
      std::cout << (std::holds_alternative<Unsafe>(result) ? "UNSAFE\n" : "UNKNOWN\n");
    }
    return 0;
  }

} // namespace tapis
