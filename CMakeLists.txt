# SPDX-License-Identifier: GPL-2.0-or-later
cmake_minimum_required(VERSION 3.24)
project(neo3x VERSION 0.0.1 LANGUAGES C CXX ASM)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    message(FATAL_ERROR "neo3x runs Windows 3.1 code natively and needs Linux on x86-64.")
endif()

add_compile_options(-Wall -Wextra)

configure_file(src/host/version.h.in ${CMAKE_BINARY_DIR}/generated/version.h @ONLY)

find_package(Threads REQUIRED)
find_program(NASM nasm REQUIRED)

# Runs the guest's 16-bit code natively: docs/CPU.md
add_library(neo3x_cpu STATIC
    src/cpu/bridge.S src/cpu/guest.cpp src/cpu/ldt.cpp src/cpu/memory.cpp src/cpu/native_cpu.cpp)
target_include_directories(neo3x_cpu PUBLIC src)

add_executable(neo3x src/host/main.cpp)
target_link_libraries(neo3x PRIVATE neo3x_cpu)
target_include_directories(neo3x PRIVATE ${CMAKE_BINARY_DIR}/generated src)

# The QEMU plugin of tools/w31probe.py (docs/DEVTOOLS.md); only for development.
find_package(PkgConfig)
if(PkgConfig_FOUND)
    pkg_check_modules(GLIB IMPORTED_TARGET glib-2.0)
endif()
find_path(QEMU_PLUGIN_INCLUDE qemu-plugin.h)
if(GLIB_FOUND AND QEMU_PLUGIN_INCLUDE)
    add_library(w31probe MODULE tools/w31probe.c)
    set_target_properties(w31probe PROPERTIES PREFIX "")
    target_include_directories(w31probe PRIVATE ${QEMU_PLUGIN_INCLUDE})
    target_link_libraries(w31probe PRIVATE PkgConfig::GLIB)
else()
    message(STATUS "w31probe is not built: it needs glib-2.0 and qemu-plugin.h")
endif()

enable_testing()
add_test(NAME neo3x_version COMMAND neo3x --version)
set_tests_properties(neo3x_version PROPERTIES PASS_REGULAR_EXPRESSION "^neo3x ${PROJECT_VERSION}")

set(CPU_FIXTURES ${CMAKE_BINARY_DIR}/cpu_fixtures)
file(MAKE_DIRECTORY ${CPU_FIXTURES})
foreach(fixture calls absent events)
    add_custom_command(OUTPUT ${CPU_FIXTURES}/${fixture}.bin
        COMMAND ${NASM} -f bin -Werror -I${CMAKE_SOURCE_DIR}/tests/cpu/ -o ${CPU_FIXTURES}/${fixture}.bin
                ${CMAKE_SOURCE_DIR}/tests/cpu/${fixture}.asm
        DEPENDS tests/cpu/${fixture}.asm tests/cpu/fixture.inc)
    list(APPEND CPU_FIXTURE_FILES ${CPU_FIXTURES}/${fixture}.bin)
endforeach()
add_executable(test_cpu tests/cpu/test_cpu.cpp ${CPU_FIXTURE_FILES})
target_link_libraries(test_cpu PRIVATE neo3x_cpu Threads::Threads)
add_test(NAME cpu_tests COMMAND test_cpu ${CPU_FIXTURES})

add_test(NAME python_tests COMMAND python3 -I ${CMAKE_SOURCE_DIR}/tests/run_tests.py)
