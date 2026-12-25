#
# Copyright (c) 2022-2026 Wael-Amine Boutglay
#

add_library(tapis_problem STATIC
        problem.cc
        aggregation/term.cc
        aggregation/endpoint.cc
        aggregation/encoding.cc
        aggregation/definitions.cc
        aggregation/lemmas.cc
        aggregation/query.cc
        aggregation/plan.cc
        io/array_lowering.cc
        analysis/chc.cc
        analysis/buckets.cc
        analysis/parameter_equalities.cc
        io/smtlib.cc
        pass.cc
        preprocessing/predicate_pruning.cc)
target_link_libraries(tapis_problem PUBLIC termface::core)

add_executable(tapis_problem_tests EXCLUDE_FROM_ALL ../tests/problem.cc)
target_link_libraries(tapis_problem_tests PRIVATE tapis_problem)

add_executable(tapis_aggregation_tests EXCLUDE_FROM_ALL ../tests/aggregation.cc)
target_link_libraries(tapis_aggregation_tests PRIVATE tapis_problem)

add_executable(tapis_bucket_tests EXCLUDE_FROM_ALL ../tests/buckets.cc)
target_link_libraries(tapis_bucket_tests PRIVATE tapis_problem tapislib termface::solver::z3)

add_executable(tapis_attribute_tests EXCLUDE_FROM_ALL ../tests/attributes.cc)
target_link_libraries(tapis_attribute_tests PRIVATE tapislib)

add_executable(tapis_equality_tests EXCLUDE_FROM_ALL ../tests/equalities.cc)
target_link_libraries(tapis_equality_tests PRIVATE tapis_problem tapislib termface::solver::z3)

add_executable(tapis_verification_tests EXCLUDE_FROM_ALL ../tests/tapis.cc)
target_link_libraries(tapis_verification_tests PRIVATE tapislib tapis_frontend)

add_executable(tapis_diagramization_tests EXCLUDE_FROM_ALL ../tests/diagramization.cc)
target_link_libraries(tapis_diagramization_tests PRIVATE tapislib)

add_executable(tapis_native_arrays_tests EXCLUDE_FROM_ALL ../tests/native_arrays.cc)
target_link_libraries(tapis_native_arrays_tests PRIVATE tapislib)

add_executable(tapis_evaluator_tests EXCLUDE_FROM_ALL ../tests/evaluator.cc)
target_link_libraries(tapis_evaluator_tests PRIVATE tapislib)

add_executable(tapis_teacher_tests EXCLUDE_FROM_ALL ../tests/teacher.cc)
target_link_libraries(tapis_teacher_tests PRIVATE tapislib)

add_library(tapis_dt STATIC
        attributes/attribute.cc
        attributes/attribute_manager.cc
        ice/datapoint.cc
        ice/hypothesis.cc
        dt/decision_tree.cc
        dt/learner.cc)
target_link_libraries(tapis_dt PUBLIC tapis_problem termface::solver::z3)

add_executable(tapis_decision_tree_tests EXCLUDE_FROM_ALL ../tests/decision_tree.cc)
target_link_libraries(tapis_decision_tree_tests PRIVATE tapis_dt)

add_executable(tapis_dt_learner_tests EXCLUDE_FROM_ALL ../tests/dt_learner.cc)
target_link_libraries(tapis_dt_learner_tests PRIVATE tapis_dt)

add_library(tapis_preprocessing STATIC
        options.cc
        quantification_plan.cc
        statistics.cc
        validation.cc
        analysis/absint/interpreter.cc
        analysis/absint/domain.cc
        analysis/absint/domains/apron.cc
        analysis/absint/domains/bool_equality.cc
        analysis/absint/domains/product.cc
        analysis/absint/invariants.cc
        analysis/boolean_correspondence.cc
        analysis/stable_parameters.cc
        preprocessing/invariant_strengthening.cc
        preprocessing/shared_predicate_factoring.cc
        preprocessing/predicate_argument_slicing.cc
        preprocessing/predicate_argument_merging.cc
        preprocessing/acyclic_predicate_elimination.cc
        preprocessing/boolean_relations.cc)
target_link_libraries(tapis_preprocessing PUBLIC tapis_problem termface::solver::z3 PRIVATE tapis_apron)

add_library(tapislib STATIC
        tapis.cc
        quantifier.cc
        aggregation/evaluator.cc

        ice/learner.cc
        ice/teacher/clause_query.cc
        ice/teacher/datapoint_extractor.cc
        ice/teacher/teacher.cc

        attributes/aggregate_preferences.cc
        attributes/attribute_synthesizer.cc
        attributes/program_term_analysis.cc
        attributes/pattern_enumerator.cc
        attributes/enumeration_terms.cc
        attributes/enumerator.cc
        attributes/domains/bound.cc
        attributes/domains/interval.cc
        attributes/domains/difference.cc
        attributes/domains/octagon.cc
        attributes/domains/octahedron.cc
        attributes/domains/polyhedra.cc
        attributes/domains/modulo.cc

        diagramization/array_family.cc
        diagramization/signatures.cc
        diagramization/lazy.cc
        diagramization/aggregation.cc
        diagramization/endpoints.cc
        diagramization/problem.cc
        diagramization/pass.cc
        diagramization/composition.cc
        diagramization/pipeline.cc
        diagramization/array_elimination.cc
        diagramization/equality.cc
        diagramization/quantification.cc

        qdt/learner.cc)
target_include_directories(tapislib SYSTEM PRIVATE "${APRON_GMP_INCLUDE_DIR}")
target_link_libraries(tapislib PUBLIC tapis_preprocessing tapis_dt PRIVATE "${APRON_GMPXX_LIBRARY}" "${APRON_GMP_LIBRARY}")

add_library(tapis_frontend STATIC
        ../external/sexpresso/sexpresso/sexpresso.cpp
        fe/smtlib/aggregates.cc
        fe/smtlib/clauses.cc
        fe/smtlib/frontend.cc
        fe/c/clauses.cc
        fe/c/compiler.cc
        fe/c/compiler_session.cc
        fe/c/decl_compiler.cc
        fe/c/expr_compiler.cc
        fe/c/frontend.cc
        fe/c/function_analysis.cc
        fe/c/path.cc
        fe/c/path_set.cc
        fe/c/quantified_loop.cc
        fe/c/semantics.cc
        fe/c/spec_parser.cc
        fe/c/stmt_compiler.cc
        fe/c/symbolic_store.cc)
target_include_directories(tapis_frontend PRIVATE
        ../external/sexpresso/sexpresso
        ../external/sexpresso/sexpresso_std)
target_include_directories(tapis_frontend SYSTEM PRIVATE ${LLVM_INCLUDE_DIRS} ${CLANG_INCLUDE_DIRS})
target_compile_options(tapis_frontend PRIVATE ${llvm_compile_options})
target_link_libraries(tapis_frontend PUBLIC tapis_problem PRIVATE clangTooling termface::smtlib)

add_executable(tapis_smtlib_tests EXCLUDE_FROM_ALL ../tests/smtlib.cc)
target_link_libraries(tapis_smtlib_tests PRIVATE tapis_frontend)

add_executable(tapis_frontend_tests EXCLUDE_FROM_ALL ../tests/frontend.cc)
target_link_libraries(tapis_frontend_tests PRIVATE tapis_frontend)

foreach(suite IN ITEMS absint relations signatures)
    add_executable(tapis_${suite}_tests EXCLUDE_FROM_ALL ../tests/${suite}.cc)
    target_link_libraries(tapis_${suite}_tests PRIVATE tapis_preprocessing)
endforeach()
