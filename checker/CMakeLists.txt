cmake_minimum_required(VERSION 3.16)
project(it_hackathon_2026_checker LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(checker_bin
    cpp/main.cpp
)

target_include_directories(checker_bin PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp
)

if(MSVC)
    target_compile_options(checker_bin PRIVATE /O2 /W4)
else()
    target_compile_options(checker_bin PRIVATE -O3 -Wall -Wextra -Wpedantic)
endif()

set_target_properties(checker_bin PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/../build"
)
