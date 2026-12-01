# Makefile for the Logger library and its sample program (Linux, WSL, macOS).
#
#   make              build release (library + sample)
#   make debug        build debug   (library + sample)
#   make release      build release (library + sample)
#   make test         build debug, run the sample and check its log output
#   make install      build and install both configs to dist/ubuntu/{debug,release}
#   make install-debug    build and install debug only
#   make install-release  build and install release only
#   make clean        remove Makefile build output (build/make/)
#   make clean-dist   remove installed output (dist/)
#
# Output (per configuration <cfg> = debug | release):
#   build/make/ubuntu/<cfg>/lib/libLogger.a     the library other projects link against
#   build/make/ubuntu/<cfg>/bin/LoggerSample    the sample program from test/sample

CC      ?= gcc
DIST_PLATFORM ?= ubuntu
AR      ?= ar

LIB_NAME    := Logger
SAMPLE      := LoggerSample
LIB_SRCS    := $(wildcard src/utils/*.c src/parser/*.c)
SAMPLE_SRC  := test/sample/main.c
HDRS        := $(wildcard include/*.h)

BUILD_ROOT  := build/make/$(DIST_PLATFORM)
RELEASE_DIR := $(BUILD_ROOT)/release
DEBUG_DIR   := $(BUILD_ROOT)/debug

WARNINGS    := -Wall -Wextra
CPPFLAGS    := -Iinclude
RELEASE_OPT := -O2 -DNDEBUG
DEBUG_OPT   := -g -O0 -DDEBUG

RELEASE_LIB    := $(RELEASE_DIR)/lib/lib$(LIB_NAME).a
DEBUG_LIB      := $(DEBUG_DIR)/lib/lib$(LIB_NAME).a
RELEASE_SAMPLE := $(RELEASE_DIR)/bin/$(SAMPLE)
DEBUG_SAMPLE   := $(DEBUG_DIR)/bin/$(SAMPLE)

RELEASE_OBJS := $(patsubst %.c,$(RELEASE_DIR)/obj/%.o,$(LIB_SRCS))
DEBUG_OBJS   := $(patsubst %.c,$(DEBUG_DIR)/obj/%.o,$(LIB_SRCS))

DIST_ROOT := dist/$(DIST_PLATFORM)

.PHONY: all release debug test install install-release install-debug clean clean-dist

all: release

release: $(RELEASE_SAMPLE)

debug: $(DEBUG_SAMPLE)

# Object files: one rule per configuration.
$(RELEASE_DIR)/obj/%.o: %.c $(HDRS)
	@mkdir -p $(@D)
	$(CC) $(WARNINGS) $(CPPFLAGS) $(RELEASE_OPT) -c $< -o $@

$(DEBUG_DIR)/obj/%.o: %.c $(HDRS)
	@mkdir -p $(@D)
	$(CC) $(WARNINGS) $(CPPFLAGS) $(DEBUG_OPT) -c $< -o $@

# Static library.
$(RELEASE_LIB): $(RELEASE_OBJS)
	@mkdir -p $(@D)
	$(AR) rcs $@ $^

$(DEBUG_LIB): $(DEBUG_OBJS)
	@mkdir -p $(@D)
	$(AR) rcs $@ $^

# Sample program, linked against the library.
$(RELEASE_SAMPLE): $(SAMPLE_SRC) $(RELEASE_LIB) $(HDRS)
	@mkdir -p $(@D)/logs
	$(CC) $(WARNINGS) $(CPPFLAGS) $(RELEASE_OPT) $(SAMPLE_SRC) -L$(RELEASE_DIR)/lib -l$(LIB_NAME) -o $@

$(DEBUG_SAMPLE): $(SAMPLE_SRC) $(DEBUG_LIB) $(HDRS)
	@mkdir -p $(@D)/logs
	$(CC) $(WARNINGS) $(CPPFLAGS) $(DEBUG_OPT) $(SAMPLE_SRC) -L$(DEBUG_DIR)/lib -l$(LIB_NAME) -o $@

# Run the sample from its bin directory (the app writes logs/ relative to CWD)
# and verify that the expected log lines were produced.
test: debug
	cd $(DEBUG_DIR)/bin && ./$(SAMPLE) && grep -q "debug message" logs/output_logs.log
	@echo "test passed"

# Install into dist/<platform>/<cfg>. Only runs after the build has succeeded.
install: install-release install-debug

install-release: $(RELEASE_SAMPLE)
	mkdir -p $(DIST_ROOT)/release/lib $(DIST_ROOT)/release/include/Logger $(DIST_ROOT)/release/bin
	cp $(RELEASE_LIB) $(DIST_ROOT)/release/lib/
	cp include/*.h $(DIST_ROOT)/release/include/Logger/
	cp $(RELEASE_SAMPLE) $(DIST_ROOT)/release/bin/
	@echo "installed to $(DIST_ROOT)/release"

install-debug: $(DEBUG_SAMPLE)
	mkdir -p $(DIST_ROOT)/debug/lib $(DIST_ROOT)/debug/include/Logger $(DIST_ROOT)/debug/bin
	cp $(DEBUG_LIB) $(DIST_ROOT)/debug/lib/
	cp include/*.h $(DIST_ROOT)/debug/include/Logger/
	cp $(DEBUG_SAMPLE) $(DIST_ROOT)/debug/bin/
	@echo "installed to $(DIST_ROOT)/debug"

clean:
	rm -rf build/make

clean-dist:
	rm -rf dist
