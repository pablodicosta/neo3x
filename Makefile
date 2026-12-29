# SPDX-License-Identifier: GPL-2.0-or-later
# Convenience wrapper around CMake.
#   make             build, and put what people get into dist/
#   make test        the fast tests
#   make test-vm     the tests that boot virtual machines (QEMU)
#   make check       everything, and no test may be skipped: run before every commit
#   make clean       removes what was compiled, and dist/
# build/tmp/ has what the tools and tests leave behind (virtual machines, test
# machines, logs); make clean keeps it.
# Paths to the media the VM tests use go in test.local.mk (not in git):
#   NEO3X_DOS_FLOPPY := /path/to/a/dos-boot-floppy.img
#   NEO3X_WIN31_MEDIA := /path/to/the/windows-3.1-disks
#   NEO3X_LIZARD := /path/to/a/lizard-checkout   (the duplicate-code check)
BUILD ?= build
-include test.local.mk
export NEO3X_DOS_FLOPPY NEO3X_WIN31_MEDIA NEO3X_LIZARD

.PHONY: all build dist test test-vm check clean

all: dist

$(BUILD)/build.ninja:
	cmake -S . -B $(BUILD) -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo

build: $(BUILD)/build.ninja
	cmake --build $(BUILD)

# Emptied, not removed: a shell may be in it.
dist: build
	mkdir -p dist
	find dist -mindepth 1 -delete
	cmake --install $(BUILD) --prefix dist --strip

test: build
	ctest --test-dir $(BUILD) --output-on-failure

test-vm: build
	python3 -I tests/run_tests.py --vm

check: build
	ctest --test-dir $(BUILD) --output-on-failure
	python3 -I tests/run_tests.py --strict
	python3 -I tests/run_tests.py --vm --strict

clean:
	rm -rf dist
	if [ -d $(BUILD) ]; then find $(BUILD) -mindepth 1 -maxdepth 1 ! -name tmp -exec rm -rf {} +; fi
