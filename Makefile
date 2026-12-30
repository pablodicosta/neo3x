# SPDX-License-Identifier: GPL-2.0-or-later
# Convenience wrapper around CMake.
#   make             build, and put what people get into dist/
#   make test        the fast tests
#   make test-vm     the tests that boot virtual machines (QEMU)
#   make lint        checks the code: leftovers, includes, likely bugs, the project's rules
#   make fix         corrects the simple things that make lint finds; look at the changes
#   make check       lint and the fast tests, none skipped: run before every commit
#   make milestone   everything, also the VM tests, none skipped: at the end of a milestone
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

.PHONY: all build dist test test-vm lint fix check milestone clean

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

# From here on a compiler warning stops the build: $(BUILD) keeps the setting.
lint: $(BUILD)/build.ninja
	cmake -S . -B $(BUILD) -DCMAKE_COMPILE_WARNING_AS_ERROR=ON > $(BUILD)/configure.log || { cat $(BUILD)/configure.log; exit 1; }
	cmake --build $(BUILD)
	python3 -I tools/lint.py --build $(BUILD)

# Without building: a missing include may be why it does not build.
fix: $(BUILD)/build.ninja
	python3 -I tools/lint.py --build $(BUILD) --fix

# The Python tests run once, outside ctest, which would accept skipped ones.
check milestone: export NEO3X_BINARY = $(abspath $(BUILD))/neo3x
check: lint
	ctest --test-dir $(BUILD) --output-on-failure --exclude-regex '^python_tests$$'
	python3 -I tests/run_tests.py --strict

milestone: check
	python3 -I tests/run_tests.py --vm --strict

clean:
	rm -rf dist
	if [ -d $(BUILD) ]; then find $(BUILD) -mindepth 1 -maxdepth 1 ! -name tmp -exec rm -rf {} +; fi
