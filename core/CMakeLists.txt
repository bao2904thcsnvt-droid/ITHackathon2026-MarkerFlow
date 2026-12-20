cmake_minimum_required(VERSION 3.16)
project(ITHackathonCoreSolver LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

find_package(OpenMP)

set(CORE_SOURCES
    src/core/json_io.cpp
    src/geometry/polygon.cpp
    src/geometry/decomposition.cpp
    src/geometry/piece.cpp
    src/geometry/collision.cpp
    src/geometry/verifier.cpp
    src/strategies/constructive.cpp
    src/strategies/block_tiling.cpp
    src/strategies/gls_optimizer.cpp
    src/strategies/solver_engine.cpp
)

add_library(nesting_core STATIC ${CORE_SOURCES})
target_include_directories(nesting_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)

if(MSVC)
    target_compile_options(nesting_core PRIVATE /O2 /W4)
else()
    target_compile_options(nesting_core PRIVATE -O3 -Wall -Wextra -Wno-unknown-pragmas)
endif()

if(OpenMP_CXX_FOUND)
    target_link_libraries(nesting_core PUBLIC OpenMP::OpenMP_CXX)
endif()

if(MINGW)
    # Fully static runtime on MinGW Windows so solver.exe has zero DLL/PATH conflicts
    target_link_options(nesting_core INTERFACE -static)
endif()

# Place final binaries directly into <repo_root>/build/
get_filename_component(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(BIN_OUT_DIR "${REPO_ROOT}/build")

add_executable(solver src/main.cpp)
target_link_libraries(solver PRIVATE nesting_core)
set_target_properties(solver PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${BIN_OUT_DIR}"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${BIN_OUT_DIR}"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${BIN_OUT_DIR}"
)

add_executable(test_core tests/test_core.cpp)
target_link_libraries(test_core PRIVATE nesting_core)
set_target_properties(test_core PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${BIN_OUT_DIR}"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${BIN_OUT_DIR}"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${BIN_OUT_DIR}"
)
