#
# Copyright (c) 2022-2026 Wael-Amine Boutglay
#

# APRON's C++ headers require C++17. Termface raises its consumers to C++23.
add_library(tapis_ai OBJECT tapis/engines/ai/apron.cc)
target_link_libraries(tapis_ai PRIVATE tapis_apron)

add_library(tapis_problem STATIC
        tapis/problem.cc
        tapis/array_lowering.cc
        tapis/analysis/buckets.cc
        tapis/analysis/parameter_equalities.cc
        tapis/problem_io.cc
        tapis/pass.cc)
target_link_libraries(tapis_problem PUBLIC termface::core)

add_executable(tapis_problem_tests EXCLUDE_FROM_ALL ../tests/problem.cc)
target_link_libraries(tapis_problem_tests PRIVATE tapis_problem tapislib hcvc)

add_executable(tapis_bucket_tests EXCLUDE_FROM_ALL ../tests/buckets.cc)
target_link_libraries(tapis_bucket_tests PRIVATE tapis_problem tapislib termface::solver::z3)

add_executable(tapis_equality_tests EXCLUDE_FROM_ALL ../tests/equalities.cc)
target_link_libraries(tapis_equality_tests PRIVATE tapis_problem tapislib termface::solver::z3)

add_executable(tapis_engine_tests EXCLUDE_FROM_ALL ../tests/engine.cc)
target_link_libraries(tapis_engine_tests PRIVATE tapislib)

add_library(tapislib STATIC
        tapis/engines/ai/ai.cc
        tapis/engines/bounds.cc
        tapis/engines/engine.cc
        tapis/engines/options.cc
        tapis/engines/statistics.cc

        tapis/engines/hornice/datapoint.cc
        tapis/engines/hornice/hornice.cc
        tapis/engines/hornice/learner.cc
        tapis/engines/hornice/teacher.cc

        tapis/engines/attributes/attribute.cc
        tapis/engines/hornice/qdt/classifier.cc
        tapis/engines/hornice/qdt/decision_tree_learner.cc
        tapis/engines/hornice/qdt/diagram.cc
        tapis/engines/hornice/qdt/diagramization/array_elimination.cc
        tapis/engines/hornice/qdt/diagramization/equality.cc
        tapis/engines/hornice/qdt/diagramization/universal.cc
        tapis/engines/attributes/enumerator.cc
        tapis/engines/attributes/new_attr_synthesizer.cc
        tapis/engines/hornice/qdt/learner.cc
        tapis/engines/hornice/qdt/quantifier.cc
        tapis/engines/horn_ice_qdt.cc
        tapis/engines/hornice/qdt/general_qdt/classifier.cc)
target_link_libraries(tapislib PUBLIC tapis_problem termface::solver::z3 PRIVATE tapis_ai tapis_apron)

add_library(hcvc STATIC
        tapis/hcvc_to_problem.cc
        hcvc/context.cc
        hcvc/module.cc
        hcvc/verifier.cc
        hcvc/clause/clause.cc
        hcvc/clause/hypergraph.cc
        hcvc/clause/predicate.cc
        hcvc/clause/set.cc
        hcvc/fe/frontend.cc
        hcvc/logic/evaluator.cc
        hcvc/logic/not_eliminator.cc
        hcvc/logic/operator.cc
        hcvc/logic/printer.cc
        hcvc/logic/substituter.cc
        hcvc/logic/term.cc
        hcvc/logic/termface.cc
        hcvc/program/function.cc
        hcvc/program/type.cc
        hcvc/program/variable.cc
        hcvc/utils/source.cc
        hcvc/utils/to_smtlib.cc

        hcvc/fe/c/cfrontend.cc
        hcvc/fe/c/compiler.cc
        hcvc/fe/c/compiler_session.cc
        hcvc/fe/c/decl_compiler.cc
        hcvc/fe/c/expr_compiler.cc
        hcvc/fe/c/function_analysis.cc
        hcvc/fe/c/path.cc
        hcvc/fe/c/path_set.cc
        hcvc/fe/c/quantified_loop.cc
        hcvc/fe/c/spec_parser.cc
        hcvc/fe/c/stmt_compiler.cc
        hcvc/fe/c/symbolic_store.cc)
target_include_directories(hcvc SYSTEM PRIVATE ${LLVM_INCLUDE_DIRS} ${CLANG_INCLUDE_DIRS})
target_compile_options(hcvc PRIVATE ${llvm_compile_options})
target_link_libraries(hcvc PRIVATE tapis_problem clangTooling)
