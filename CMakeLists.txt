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
find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
pkg_check_modules(GIO REQUIRED IMPORTED_TARGET gio-2.0)

# Runs the guest's 16-bit code natively: docs/CPU.md
add_library(neo3x_cpu STATIC
    src/cpu/bridge.S src/cpu/guest.cpp src/cpu/instruction.cpp src/cpu/ldt.cpp src/cpu/memory.cpp src/cpu/native_cpu.cpp)
target_include_directories(neo3x_cpu PUBLIC src)

# KERNEL and DOS: docs/KERNEL.md; the drivers: docs/DRIVERS.md
add_library(neo3x_kernel STATIC
    src/dos/cd_image.cpp src/dos/disk.cpp src/dos/dos.cpp src/dos/files.cpp src/dos/floppy_image.cpp src/dos/host_folder.cpp src/dos/late_writer.cpp
    src/dos/sectors.cpp src/dos/setup_batch.cpp src/dos/sharing.cpp
    src/drivers/absent.cpp src/drivers/cd_rom.cpp src/drivers/dib.cpp src/drivers/display.cpp src/drivers/drawing.cpp src/drivers/palette.cpp
    src/drivers/drivers.cpp src/drivers/input.cpp src/drivers/joystick.cpp src/drivers/keyboard.cpp src/drivers/keyboard_layout.cpp
    src/drivers/midi.cpp src/drivers/mouse.cpp src/drivers/raster.cpp src/drivers/screen.cpp src/drivers/surface.cpp
    src/drivers/sound.cpp src/drivers/sound_client.cpp src/drivers/system.cpp src/drivers/text.cpp src/drivers/timer.cpp src/drivers/wave.cpp src/drivers/wave_in.cpp
    src/kernel/atom.cpp src/kernel/call_log.cpp src/kernel/catchers.cpp src/kernel/dpmi.cpp src/kernel/environment.cpp src/kernel/file.cpp src/kernel/global_heap.cpp src/kernel/interrupts.cpp
    src/kernel/kernel.cpp src/kernel/loader.cpp src/kernel/local_heap.cpp src/kernel/memory.cpp
    src/kernel/messages.cpp src/kernel/module_functions.cpp src/kernel/ne_builder.cpp src/kernel/notices.cpp src/kernel/own_loader.cpp src/kernel/ports.cpp src/kernel/profile.cpp
    src/kernel/resource.cpp
    src/kernel/selector.cpp src/kernel/strings.cpp src/kernel/system.cpp src/kernel/task.cpp src/kernel/toolhelp.cpp src/kernel/toolhelp_insides.cpp
    src/kernel/virtual_devices.cpp src/kernel/windows.cpp
    src/sound/cd_player.cpp src/sound/player.cpp src/sound/recorder.cpp src/sound/synth.cpp
    src/winsock/names.cpp src/winsock/network.cpp src/winsock/sockets.cpp src/winsock/winsock.cpp)
target_link_libraries(neo3x_kernel PUBLIC neo3x_cpu Threads::Threads)

# The window, or a script in its place
add_library(neo3x_host STATIC src/host/canvas.cpp src/host/disks.cpp src/host/file_chooser.cpp src/host/input_script.cpp src/host/sound.cpp
    src/host/status_bar.cpp src/host/window.cpp)
target_link_libraries(neo3x_host PUBLIC neo3x_kernel PkgConfig::SDL2 PkgConfig::GIO Threads::Threads)

add_executable(neo3x src/host/main.cpp)
target_link_libraries(neo3x PRIVATE neo3x_host)
target_include_directories(neo3x PRIVATE ${CMAKE_BINARY_DIR}/generated src)

# What people get, and nothing else: `make` puts it into dist/.
install(TARGETS neo3x RUNTIME DESTINATION .)
install(FILES COPYING NOTICE DESTINATION .)
install(DIRECTORY setup DESTINATION . FILES_MATCHING PATTERN "*.py" PATTERN "toolkit.json"
    PATTERN "__pycache__" EXCLUDE)

# The QEMU plugin of tools/w31probe.py (docs/DEVTOOLS.md); only for development.
pkg_check_modules(GLIB IMPORTED_TARGET glib-2.0)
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
target_include_directories(test_cpu PRIVATE tests)
add_test(NAME cpu_tests COMMAND test_cpu ${CPU_FIXTURES})

add_executable(test_kernel tests/kernel/test_kernel.cpp)
target_link_libraries(test_kernel PRIVATE neo3x_kernel)
target_include_directories(test_kernel PRIVATE tests)
add_test(NAME kernel_tests COMMAND test_kernel)
add_library(slow_disk MODULE tests/kernel/slow_disk.cpp) # for test_kernel.py

add_executable(test_window tests/host/test_window.cpp)
target_link_libraries(test_window PRIVATE neo3x_host)
target_include_directories(test_window PRIVATE tests)
add_test(NAME window_tests COMMAND test_window)

add_executable(test_status_bar tests/host/test_status_bar.cpp)
target_link_libraries(test_status_bar PRIVATE neo3x_host)
target_include_directories(test_status_bar PRIVATE tests)
add_test(NAME status_bar_tests COMMAND test_status_bar)

add_executable(test_sound tests/sound/test_sound.cpp)
target_link_libraries(test_sound PRIVATE neo3x_kernel)
target_include_directories(test_sound PRIVATE tests)
add_test(NAME sound_tests COMMAND test_sound)

add_test(NAME python_tests COMMAND python3 -I ${CMAKE_SOURCE_DIR}/tests/run_tests.py)
set_tests_properties(python_tests PROPERTIES ENVIRONMENT "NEO3X_BINARY=$<TARGET_FILE:neo3x>")
