#
# Copyright (c) 2022-2026 Wael-Amine Boutglay
#

add_library(tapis_problem STATIC
        problem.cc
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

add_executable(tapis_bucket_tests EXCLUDE_FROM_ALL ../tests/buckets.cc)
target_link_libraries(tapis_bucket_tests PRIVATE tapis_problem tapislib termface::solver::z3)

add_executable(tapis_attribute_tests EXCLUDE_FROM_ALL ../tests/attributes.cc)
target_link_libraries(tapis_attribute_tests PRIVATE tapislib)

add_executable(tapis_equality_tests EXCLUDE_FROM_ALL ../tests/equalities.cc)
target_link_libraries(tapis_equality_tests PRIVATE tapis_problem tapislib termface::solver::z3)

add_executable(tapis_engine_tests EXCLUDE_FROM_ALL ../tests/engine.cc)
target_link_libraries(tapis_engine_tests PRIVATE tapislib tapis_frontend)

add_executable(tapis_teacher_tests EXCLUDE_FROM_ALL ../tests/teacher.cc)
target_link_libraries(tapis_teacher_tests PRIVATE tapislib)

add_library(tapis_dt STATIC
        engines/attributes/attribute.cc
        engines/attributes/attribute_manager.cc
        engines/hornice/datapoint.cc
        engines/hornice/hypothesis.cc
        engines/hornice/dt/decision_tree.cc
        engines/hornice/dt/learner.cc)
target_link_libraries(tapis_dt PUBLIC tapis_problem termface::solver::z3)

add_executable(tapis_decision_tree_tests EXCLUDE_FROM_ALL ../tests/decision_tree.cc)
target_link_libraries(tapis_decision_tree_tests PRIVATE tapis_dt)

add_executable(tapis_dt_learner_tests EXCLUDE_FROM_ALL ../tests/dt_learner.cc)
target_link_libraries(tapis_dt_learner_tests PRIVATE tapis_dt)

add_library(tapis_preprocessing STATIC
        options.cc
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
        engines/engine.cc

        engines/hornice/hornice.cc
        engines/hornice/learner.cc
        engines/hornice/teacher/clause_query.cc
        engines/hornice/teacher/datapoint_extractor.cc
        engines/hornice/teacher/teacher.cc

        engines/attributes/attribute_synthesizer.cc
        engines/attributes/program_term_analysis.cc
        engines/attributes/pattern_enumerator.cc
        engines/attributes/enumeration_terms.cc
        engines/attributes/enumerator.cc
        engines/attributes/domains/bound.cc
        engines/attributes/domains/interval.cc
        engines/attributes/domains/difference.cc
        engines/attributes/domains/octagon.cc
        engines/attributes/domains/octahedron.cc
        engines/attributes/domains/polyhedra.cc
        engines/attributes/domains/modulo.cc

        engines/hornice/qdt/diagram.cc
        engines/hornice/qdt/diagramization/array_elimination.cc
        engines/hornice/qdt/diagramization/equality.cc
        engines/hornice/qdt/diagramization/universal.cc
        engines/hornice/qdt/learner.cc
        engines/hornice/qdt/quantifier.cc
        engines/horn_ice_qdt.cc)
target_link_libraries(tapislib PUBLIC tapis_preprocessing tapis_dt)

add_library(tapis_frontend STATIC
        ../external/sexpresso/sexpresso/sexpresso.cpp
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
target_link_libraries(tapis_frontend PUBLIC tapis_problem PRIVATE clangTooling)

add_executable(tapis_frontend_tests EXCLUDE_FROM_ALL ../tests/frontend.cc)
target_link_libraries(tapis_frontend_tests PRIVATE tapis_frontend)

foreach(suite IN ITEMS absint relations signatures)
    add_executable(tapis_${suite}_tests EXCLUDE_FROM_ALL ../tests/${suite}.cc)
    target_link_libraries(tapis_${suite}_tests PRIVATE tapis_preprocessing)
endforeach()
