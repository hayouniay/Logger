cmake_minimum_required(VERSION 3.20)

project(Logger
    VERSION 1.0.0
    DESCRIPTION "Simple C logging library and demo application"
    LANGUAGES C)

# Default to Debug for single-config generators (Makefiles, Ninja) when no type is given.
get_property(_LOGGER_MULTI_CONFIG GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT _LOGGER_MULTI_CONFIG AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)   # the code relies on POSIX/GNU helpers such as asprintf on glibc

# All binaries go to <build>/bin so that run and test tasks have one predictable location.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_DEBUG   "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin")

add_executable(Logger
    src/main.c
    src/utils/logger.c
    src/utils/timer.c
    src/parser/parcer.c)

target_include_directories(Logger PRIVATE include)

if(MSVC)
    target_compile_options(Logger PRIVATE /W3)
    target_compile_definitions(Logger PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE)
else()
    target_compile_options(Logger PRIVATE -Wall -Wextra)
endif()

# The application writes logs/output_logs.log relative to its working directory.
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/bin/logs")

include(CTest)
if(BUILD_TESTING)
    add_test(NAME logger_runs
        COMMAND $<TARGET_FILE:Logger>
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

    add_test(NAME logger_writes_log
        COMMAND ${CMAKE_COMMAND}
                -DLOG_FILE=${CMAKE_BINARY_DIR}/bin/logs/output_logs.log
                -P ${CMAKE_SOURCE_DIR}/tests/check_log.cmake)
    set_tests_properties(logger_writes_log PROPERTIES DEPENDS logger_runs)
endif()
