# SPDX-License-Identifier: GPL-2.0-or-later
# Convenience wrapper around CMake: `make`, `make test`, `make clean`.
BUILD ?= build

.PHONY: all build test clean

all: build

$(BUILD)/build.ninja:
	cmake -S . -B $(BUILD) -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo

build: $(BUILD)/build.ninja
	cmake --build $(BUILD)

test: build
	ctest --test-dir $(BUILD) --output-on-failure

clean:
	rm -rf $(BUILD)
