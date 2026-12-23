#
# Copyright (c) 2022-2026 Wael-Amine Boutglay
#

cmake_minimum_required(VERSION 3.31)

project(tapis)

set(CMAKE_CXX_STANDARD 17)

if (NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif ()
string(APPEND CMAKE_CXX_FLAGS_RELEASE " -O3")
string(APPEND CMAKE_CC_FLAGS_RELEASE " -O3")

include_directories(include)

block()
    # Keep Termface's GoogleTest dependency out of the Tapis build.
    set(BUILD_TESTING OFF)
    add_subdirectory(external/termface EXCLUDE_FROM_ALL)
endblock()

include_directories(external/rope.hh/include)
include_directories(external/sexpresso/sexpresso)
include_directories(external/sexpresso/sexpresso_std)

include(cmake/FetchAPRON.cmake)

find_package(LLVM QUIET CONFIG)
if(NOT LLVM_FOUND)
    if(UNIX AND NOT CMAKE_CROSSCOMPILING)
        find_program(TAPIS_BREW_EXECUTABLE NAMES brew
            PATHS /opt/homebrew/bin /usr/local/bin /home/linuxbrew/.linuxbrew/bin)
        if(TAPIS_BREW_EXECUTABLE)
            execute_process(COMMAND "${TAPIS_BREW_EXECUTABLE}" --prefix llvm
                OUTPUT_VARIABLE llvm_prefix_hint
                OUTPUT_STRIP_TRAILING_WHITESPACE
                ERROR_QUIET)
        endif()
    endif()
    find_package(LLVM REQUIRED CONFIG HINTS ${llvm_prefix_hint})
endif()

find_package(Clang ${LLVM_PACKAGE_VERSION} EXACT REQUIRED CONFIG
    HINTS "${LLVM_DIR}/../clang" "${LLVM_INSTALL_PREFIX}")
separate_arguments(llvm_compile_options NATIVE_COMMAND "${LLVM_DEFINITIONS}")

add_subdirectory(src)

add_executable(tapis src/tapis/bin/tapis.cc external/sexpresso/sexpresso/sexpresso.cpp)
target_link_libraries(tapis PRIVATE tapislib hcvc)
