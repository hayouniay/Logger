# Makefile for the Logger project (Linux, WSL and macOS with GNU make + gcc/clang).
#
#   make              build release
#   make debug        build debug
#   make release      build release
#   make test         build debug, run the app and check its log output
#   make clean        remove all build output
#
# Output: build/make/<config>/bin/Logger

CC      ?= gcc
TARGET  := Logger
SRCS    := $(wildcard src/*.c src/utils/*.c src/parser/*.c)
HDRS    := $(wildcard include/*.h)

BUILD_ROOT  := build/make
RELEASE_DIR := $(BUILD_ROOT)/release
DEBUG_DIR   := $(BUILD_ROOT)/debug

WARNINGS    := -Wall -Wextra
INCLUDES    := -Iinclude
RELEASE_OPT := -O2 -DNDEBUG
DEBUG_OPT   := -g -O0 -DDEBUG

.PHONY: all release debug test clean

all: release

release: $(RELEASE_DIR)/bin/$(TARGET)

debug: $(DEBUG_DIR)/bin/$(TARGET)

$(RELEASE_DIR)/bin/$(TARGET): $(SRCS) $(HDRS)
	@mkdir -p $(@D)/logs
	$(CC) $(WARNINGS) $(INCLUDES) $(RELEASE_OPT) $(SRCS) -o $@

$(DEBUG_DIR)/bin/$(TARGET): $(SRCS) $(HDRS)
	@mkdir -p $(@D)/logs
	$(CC) $(WARNINGS) $(INCLUDES) $(DEBUG_OPT) $(SRCS) -o $@

# Run the debug binary from its bin directory (the app writes logs/ relative to CWD)
# and verify that the expected log lines were produced.
test: debug
	cd $(DEBUG_DIR)/bin && ./$(TARGET) && grep -q "debug message" logs/output_logs.log
	@echo "test passed"

clean:
	rm -rf $(BUILD_ROOT)
