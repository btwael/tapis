#
# Copyright (c) 2022-2026 Wael-Amine Boutglay
#

# APRON's C++ headers require C++17. Termface raises its consumers to C++23.
add_library(tapis_ai OBJECT engines/ai/apron.cc)
target_link_libraries(tapis_ai PRIVATE tapis_apron)

add_library(tapis_problem STATIC
        problem.cc
        array_lowering.cc
        analysis/buckets.cc
        analysis/parameter_equalities.cc
        problem_io.cc
        pass.cc
        query_slice.cc)
target_link_libraries(tapis_problem PUBLIC termface::core)

add_executable(tapis_problem_tests EXCLUDE_FROM_ALL ../tests/problem.cc)
target_link_libraries(tapis_problem_tests PRIVATE tapis_problem)

add_executable(tapis_bucket_tests EXCLUDE_FROM_ALL ../tests/buckets.cc)
target_link_libraries(tapis_bucket_tests PRIVATE tapis_problem tapislib termface::solver::z3)

add_executable(tapis_equality_tests EXCLUDE_FROM_ALL ../tests/equalities.cc)
target_link_libraries(tapis_equality_tests PRIVATE tapis_problem tapislib termface::solver::z3)

add_executable(tapis_engine_tests EXCLUDE_FROM_ALL ../tests/engine.cc)
target_link_libraries(tapis_engine_tests PRIVATE tapislib)

add_library(tapislib STATIC
        engines/ai/ai.cc
        engines/bounds.cc
        engines/engine.cc
        engines/options.cc
        engines/statistics.cc

        engines/hornice/datapoint.cc
        engines/hornice/hornice.cc
        engines/hornice/learner.cc
        engines/hornice/teacher.cc

        engines/attributes/attribute.cc
        engines/hornice/qdt/classifier.cc
        engines/hornice/qdt/decision_tree_learner.cc
        engines/hornice/qdt/diagram.cc
        engines/hornice/qdt/diagramization/array_elimination.cc
        engines/hornice/qdt/diagramization/equality.cc
        engines/hornice/qdt/diagramization/universal.cc
        engines/attributes/enumerator.cc
        engines/attributes/new_attr_synthesizer.cc
        engines/hornice/qdt/learner.cc
        engines/hornice/qdt/quantifier.cc
        engines/horn_ice_qdt.cc
        engines/hornice/qdt/general_qdt/classifier.cc)
target_include_directories(tapislib PRIVATE ../external/rope.hh/include)
target_link_libraries(tapislib PUBLIC tapis_problem termface::solver::z3 PRIVATE tapis_ai tapis_apron)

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
