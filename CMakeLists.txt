cmake_minimum_required(VERSION 3.20)

project(Logger
    VERSION 1.0.0
    DESCRIPTION "Simple C logging library"
    LANGUAGES C)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(CTest)

# Default to Debug for single-config generators (Makefiles, Ninja) when no type is given.
get_property(_LOGGER_MULTI_CONFIG GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT _LOGGER_MULTI_CONFIG AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)   # glibc helpers such as asprintf need GNU extensions

# Output layout (one predictable location per artifact type):
#   <build>/lib/   static library
#   <build>/bin/   sample executable and its logs/ directory
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY         "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_DEBUG   "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY         "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_DEBUG   "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin")

# ---------------------------------------------------------------------------
# Library
# ---------------------------------------------------------------------------
add_library(Logger STATIC
    src/utils/logger.c
    src/utils/timer.c
    src/parser/parcer.c)
add_library(Logger::Logger ALIAS Logger)

target_include_directories(Logger
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/Logger>)

if(MSVC)
    target_compile_options(Logger PRIVATE /W3)
    target_compile_definitions(Logger PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE)
else()
    target_compile_options(Logger PRIVATE -Wall -Wextra)
endif()

# ---------------------------------------------------------------------------
# Sample program (test/sample) - uses the library the same way a consumer would
# ---------------------------------------------------------------------------
add_executable(LoggerSample test/sample/main.c)
target_link_libraries(LoggerSample PRIVATE Logger::Logger)

if(MSVC)
    target_compile_options(LoggerSample PRIVATE /W3)
else()
    target_compile_options(LoggerSample PRIVATE -Wall -Wextra)
endif()

# The library writes logs/output_logs.log relative to the working directory.
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/bin/logs")

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(BUILD_TESTING)
    add_test(NAME logger_sample_runs
        COMMAND $<TARGET_FILE:LoggerSample>
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

    add_test(NAME logger_sample_writes_log
        COMMAND ${CMAKE_COMMAND}
                -DLOG_FILE=${CMAKE_BINARY_DIR}/bin/logs/output_logs.log
                -P ${CMAKE_CURRENT_SOURCE_DIR}/test/check_log.cmake)
    set_tests_properties(logger_sample_writes_log PROPERTIES DEPENDS logger_sample_runs)
endif()

# ---------------------------------------------------------------------------
# Install and package config, so other projects can do:
#     find_package(Logger REQUIRED)
#     target_link_libraries(my_app PRIVATE Logger::Logger)
# ---------------------------------------------------------------------------
install(TARGETS Logger
    EXPORT LoggerTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})

install(TARGETS LoggerSample
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

install(DIRECTORY include/
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/Logger
    FILES_MATCHING PATTERN "*.h")

install(EXPORT LoggerTargets
    FILE LoggerTargets.cmake
    NAMESPACE Logger::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Logger)

configure_package_config_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/LoggerConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/LoggerConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Logger)

write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/LoggerConfigVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion)

install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/LoggerConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/LoggerConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Logger)
