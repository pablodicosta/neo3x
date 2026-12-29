# SPDX-License-Identifier: GPL-2.0-or-later
cmake_minimum_required(VERSION 3.24)
project(neo3x VERSION 0.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    message(FATAL_ERROR "neo3x runs Windows 3.1 code natively and needs Linux on x86-64.")
endif()

add_compile_options(-Wall -Wextra)

configure_file(src/host/version.h.in ${CMAKE_BINARY_DIR}/generated/version.h @ONLY)

add_executable(neo3x src/host/main.cpp)
target_include_directories(neo3x PRIVATE ${CMAKE_BINARY_DIR}/generated src)

enable_testing()
add_test(NAME neo3x_version COMMAND neo3x --version)
set_tests_properties(neo3x_version PROPERTIES PASS_REGULAR_EXPRESSION "^neo3x ${PROJECT_VERSION}")
add_test(NAME python_tests COMMAND python3 -I ${CMAKE_SOURCE_DIR}/tests/run_tests.py)
