include(ExternalProject)

find_program(APRON_MAKE NAMES gmake make)
find_path(APRON_GMP_INCLUDE_DIR gmp.h HINTS /opt/homebrew/include)
find_path(APRON_MPFR_INCLUDE_DIR mpfr.h HINTS /opt/homebrew/include)
find_library(APRON_GMP_LIBRARY gmp HINTS /opt/homebrew/lib)
find_library(APRON_GMPXX_LIBRARY gmpxx HINTS /opt/homebrew/lib)
find_library(APRON_MPFR_LIBRARY mpfr HINTS /opt/homebrew/lib)

foreach(dependency IN ITEMS APRON_MAKE APRON_GMP_INCLUDE_DIR APRON_MPFR_INCLUDE_DIR
        APRON_GMP_LIBRARY APRON_GMPXX_LIBRARY APRON_MPFR_LIBRARY)
    if(NOT ${dependency})
        message(FATAL_ERROR "APRON requires GNU Make and GMP/MPFR development files. Could not find ${dependency}.")
    endif()
endforeach()

set(apron_prefix "${CMAKE_CURRENT_BINARY_DIR}/_deps/apron")
set(apron_include_flags "-I${APRON_GMP_INCLUDE_DIR} -I${APRON_MPFR_INCLUDE_DIR}")
get_filename_component(gmp_libdir "${APRON_GMP_LIBRARY}" DIRECTORY)
get_filename_component(gmpxx_libdir "${APRON_GMPXX_LIBRARY}" DIRECTORY)
get_filename_component(mpfr_libdir "${APRON_MPFR_LIBRARY}" DIRECTORY)

set(apron_libraries)
foreach(library IN ITEMS apronxx boxD octD polkaMPQ apron)
    list(APPEND apron_libraries "${apron_prefix}/lib/lib${library}.a")
endforeach()

# APRON's C++ build uses the C libraries. Run the two Make targets in order.
# Stage the install in the build step so CMake 3.17 can track the archives.
ExternalProject_Add(tapis_apron_external
    PREFIX "${apron_prefix}"
    GIT_REPOSITORY https://github.com/antoinemine/apron.git
    GIT_TAG 78f8369778f1f1627ea00c418cd88e658dcd58e6
    UPDATE_DISCONNECTED TRUE
    BUILD_IN_SOURCE TRUE
    CONFIGURE_COMMAND "${CMAKE_COMMAND}" -E env
        "CC=${CMAKE_C_COMPILER}"
        "CXX=${CMAKE_CXX_COMPILER}"
        "CFLAGS=${CMAKE_C_FLAGS} ${apron_include_flags}"
        "CXXFLAGS=${CMAKE_CXX_FLAGS} -std=c++17 ${apron_include_flags}"
        "LDFLAGS=-L${gmp_libdir} -L${gmpxx_libdir} -L${mpfr_libdir}"
        <SOURCE_DIR>/configure -prefix <INSTALL_DIR>
        -no-ocaml -no-java -no-ppl -no-pplite -no-glpk -no-strip
    BUILD_COMMAND "${APRON_MAKE}" -j4 c
        COMMAND "${APRON_MAKE}" -j4 cxx
        COMMAND "${APRON_MAKE}" install
    INSTALL_COMMAND ""
    BUILD_BYPRODUCTS ${apron_libraries}
    LOG_CONFIGURE TRUE
    LOG_BUILD TRUE
    LOG_OUTPUT_ON_FAILURE TRUE)

add_library(tapis_apron INTERFACE)
add_dependencies(tapis_apron tapis_apron_external)
target_include_directories(tapis_apron SYSTEM INTERFACE
    "${apron_prefix}/include" "${APRON_GMP_INCLUDE_DIR}" "${APRON_MPFR_INCLUDE_DIR}")
target_link_libraries(tapis_apron INTERFACE ${apron_libraries}
    "${APRON_GMPXX_LIBRARY}" "${APRON_MPFR_LIBRARY}" "${APRON_GMP_LIBRARY}")
if(UNIX)
    target_link_libraries(tapis_apron INTERFACE m)
endif()
