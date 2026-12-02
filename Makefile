# Makefile for the Logger library and its sample programs (Linux, WSL, macOS).
#
#   make              build release (static + shared library, samples)
#   make debug        build debug   (static + shared library, samples)
#   make release      build release (library + samples)
#   make test         build debug, run the samples and the runtime reload test
#   make install      build and install both configs to dist/ubuntu/{debug,release}
#   make install-debug    build and install debug only
#   make install-release  build and install release only
#   make clean        remove Makefile build output (build/make/)
#   make clean-dist   remove installed output (dist/)
#
# Output (per configuration <cfg> = debug | release):
#   build/make/ubuntu/<cfg>/lib/libLogger.a     static library
#   build/make/ubuntu/<cfg>/lib/libLogger.so    shared library
#   build/make/ubuntu/<cfg>/bin/LoggerSample        sample (static)
#   build/make/ubuntu/<cfg>/bin/LoggerSampleShared  sample (shared)
#   build/make/ubuntu/<cfg>/bin/LoggerReloadTest    runtime reconfiguration test

CC      ?= gcc
DIST_PLATFORM ?= ubuntu
AR      ?= ar

LIB_NAME    := Logger
SAMPLE      := LoggerSample
SAMPLE_SHARED := LoggerSampleShared
RELOAD_TEST := LoggerReloadTest
RUNTIME_TEST := LoggerRuntimeTest
LIB_SRCS    := $(wildcard src/utils/*.c)
SAMPLE_SRC  := test/sample/main.c
RELOAD_SRC  := test/reload/reload_test.c
RUNTIME_SRC := test/runtime/runtime_test.c
HDRS        := $(wildcard include/*.h)

BUILD_ROOT  := build/make/$(DIST_PLATFORM)
RELEASE_DIR := $(BUILD_ROOT)/release
DEBUG_DIR   := $(BUILD_ROOT)/debug

WARNINGS    := -Wall -Wextra
CPPFLAGS    := -Iinclude
PIC         := -fPIC -fvisibility=hidden
RELEASE_OPT := -O2 -DNDEBUG
DEBUG_OPT   := -g -O0 -DDEBUG
LDLIBS      := -lpthread

RELEASE_LIB    := $(RELEASE_DIR)/lib/lib$(LIB_NAME).a
RELEASE_SO     := $(RELEASE_DIR)/lib/lib$(LIB_NAME).so
DEBUG_LIB      := $(DEBUG_DIR)/lib/lib$(LIB_NAME).a
DEBUG_SO       := $(DEBUG_DIR)/lib/lib$(LIB_NAME).so
RELEASE_SAMPLE := $(RELEASE_DIR)/bin/$(SAMPLE)
DEBUG_SAMPLE   := $(DEBUG_DIR)/bin/$(SAMPLE)
RELEASE_SAMPLE_SHARED := $(RELEASE_DIR)/bin/$(SAMPLE_SHARED)
DEBUG_SAMPLE_SHARED   := $(DEBUG_DIR)/bin/$(SAMPLE_SHARED)
RELEASE_RELOAD := $(RELEASE_DIR)/bin/$(RELOAD_TEST)
DEBUG_RELOAD   := $(DEBUG_DIR)/bin/$(RELOAD_TEST)
RELEASE_RUNTIME := $(RELEASE_DIR)/bin/$(RUNTIME_TEST)
DEBUG_RUNTIME   := $(DEBUG_DIR)/bin/$(RUNTIME_TEST)

RELEASE_OBJS := $(patsubst %.c,$(RELEASE_DIR)/obj/%.o,$(LIB_SRCS))
DEBUG_OBJS   := $(patsubst %.c,$(DEBUG_DIR)/obj/%.o,$(LIB_SRCS))

DIST_ROOT := dist/$(DIST_PLATFORM)

.PHONY: all release debug test install install-release install-debug clean clean-dist

all: release

release: $(RELEASE_SAMPLE) $(RELEASE_SAMPLE_SHARED) $(RELEASE_RELOAD) $(RELEASE_RUNTIME)

debug: $(DEBUG_SAMPLE) $(DEBUG_SAMPLE_SHARED) $(DEBUG_RELOAD) $(DEBUG_RUNTIME)

# Object files: one rule per configuration (position independent, so they
# can go into both the static and the shared library).
$(RELEASE_DIR)/obj/%.o: %.c $(HDRS)
	@mkdir -p $(@D)
	$(CC) $(WARNINGS) $(CPPFLAGS) $(RELEASE_OPT) $(PIC) -c $< -o $@

$(DEBUG_DIR)/obj/%.o: %.c $(HDRS)
	@mkdir -p $(@D)
	$(CC) $(WARNINGS) $(CPPFLAGS) $(DEBUG_OPT) $(PIC) -c $< -o $@

# Static and shared libraries.
$(RELEASE_LIB): $(RELEASE_OBJS)
	@mkdir -p $(@D)
	$(AR) rcs $@ $^

$(DEBUG_LIB): $(DEBUG_OBJS)
	@mkdir -p $(@D)
	$(AR) rcs $@ $^

$(RELEASE_SO): $(RELEASE_OBJS)
	@mkdir -p $(@D)
	$(CC) -shared -o $@ $^ $(LDLIBS)

$(DEBUG_SO): $(DEBUG_OBJS)
	@mkdir -p $(@D)
	$(CC) -shared -o $@ $^ $(LDLIBS)

# Samples. The shared sample finds libLogger.so through its RPATH.
$(RELEASE_SAMPLE): $(SAMPLE_SRC) $(RELEASE_LIB) $(HDRS)
	@mkdir -p $(@D)
	$(CC) $(WARNINGS) $(CPPFLAGS) $(RELEASE_OPT) $(SAMPLE_SRC) $(RELEASE_LIB) $(LDLIBS) -o $@

$(DEBUG_SAMPLE): $(SAMPLE_SRC) $(DEBUG_LIB) $(HDRS)
	@mkdir -p $(@D)
	$(CC) $(WARNINGS) $(CPPFLAGS) $(DEBUG_OPT) $(SAMPLE_SRC) $(DEBUG_LIB) $(LDLIBS) -o $@

$(RELEASE_SAMPLE_SHARED): $(SAMPLE_SRC) $(RELEASE_SO) $(HDRS)
	@mkdir -p $(@D)
	$(CC) $(WARNINGS) $(CPPFLAGS) $(RELEASE_OPT) $(SAMPLE_SRC) -L$(RELEASE_DIR)/lib -lLogger \
		-Wl,-rpath,'$$ORIGIN/../lib' -o $@

$(DEBUG_SAMPLE_SHARED): $(SAMPLE_SRC) $(DEBUG_SO) $(HDRS)
	@mkdir -p $(@D)
	$(CC) $(WARNINGS) $(CPPFLAGS) $(DEBUG_OPT) $(SAMPLE_SRC) -L$(DEBUG_DIR)/lib -lLogger \
		-Wl,-rpath,'$$ORIGIN/../lib' -o $@

$(RELEASE_RELOAD): $(RELOAD_SRC) $(RELEASE_LIB) $(HDRS)
	@mkdir -p $(@D)
	$(CC) $(WARNINGS) $(CPPFLAGS) $(RELEASE_OPT) $(RELOAD_SRC) $(RELEASE_LIB) $(LDLIBS) -o $@

$(DEBUG_RELOAD): $(RELOAD_SRC) $(DEBUG_LIB) $(HDRS)
	@mkdir -p $(@D)
	$(CC) $(WARNINGS) $(CPPFLAGS) $(DEBUG_OPT) $(RELOAD_SRC) $(DEBUG_LIB) $(LDLIBS) -o $@

$(RELEASE_RUNTIME): $(RUNTIME_SRC) $(RELEASE_LIB) $(HDRS)
	@mkdir -p $(@D)
	$(CC) $(WARNINGS) $(CPPFLAGS) $(RELEASE_OPT) $(RUNTIME_SRC) $(RELEASE_LIB) $(LDLIBS) -o $@

$(DEBUG_RUNTIME): $(RUNTIME_SRC) $(DEBUG_LIB) $(HDRS)
	@mkdir -p $(@D)
	$(CC) $(WARNINGS) $(CPPFLAGS) $(DEBUG_OPT) $(RUNTIME_SRC) $(DEBUG_LIB) $(LDLIBS) -o $@

# Run the programs from their bin directory. The log directory is removed
# first, so the test proves the logger creates it at launch.
test: debug
	cp configs/logconfig.conf $(DEBUG_DIR)/bin/
	rm -rf $(DEBUG_DIR)/bin/logs
	cd $(DEBUG_DIR)/bin && ./$(SAMPLE) --once && grep -q "debug message" logs/output_logs.log
	cd $(DEBUG_DIR)/bin && ./$(SAMPLE_SHARED) --once
	cd $(DEBUG_DIR)/bin && ./$(RELOAD_TEST)
	cd $(DEBUG_DIR)/bin && ./$(RUNTIME_TEST)
	@echo "test passed"

# Install into dist/<platform>/<cfg>. Only runs after the build has succeeded.
install: install-release install-debug

install-release: release
	mkdir -p $(DIST_ROOT)/release/lib $(DIST_ROOT)/release/include/Logger $(DIST_ROOT)/release/bin
	cp $(RELEASE_LIB) $(RELEASE_SO) $(DIST_ROOT)/release/lib/
	cp include/*.h $(DIST_ROOT)/release/include/Logger/
	cp $(RELEASE_SAMPLE) $(DIST_ROOT)/release/bin/
	@echo "installed to $(DIST_ROOT)/release"

install-debug: debug
	mkdir -p $(DIST_ROOT)/debug/lib $(DIST_ROOT)/debug/include/Logger $(DIST_ROOT)/debug/bin
	cp $(DEBUG_LIB) $(DEBUG_SO) $(DIST_ROOT)/debug/lib/
	cp include/*.h $(DIST_ROOT)/debug/include/Logger/
	cp $(DEBUG_SAMPLE) $(DIST_ROOT)/debug/bin/
	@echo "installed to $(DIST_ROOT)/debug"

clean:
	rm -rf build/make

clean-dist:
	rm -rf dist
