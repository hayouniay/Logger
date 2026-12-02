cmake_minimum_required(VERSION 3.20)

project(Logger
    VERSION 1.1.0
    DESCRIPTION "Simple C logging library with runtime configuration"
    LANGUAGES C)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(CTest)

option(LOGGER_BUILD_SHARED "Also build the shared library (libLogger.so / Logger.dll)" ON)

# Default to Debug for single-config generators (Makefiles, Ninja) when no type is given.
get_property(_LOGGER_MULTI_CONFIG GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT _LOGGER_MULTI_CONFIG AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)   # glibc helpers such as asprintf need GNU extensions

# Output layout (one predictable location per artifact type):
#   <build>/lib/   static and shared libraries
#   <build>/bin/   sample executables, tests and the logs/ directory
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY         "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY         "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY         "${CMAKE_BINARY_DIR}/bin")
foreach(cfg DEBUG RELEASE)
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_${cfg} "${CMAKE_BINARY_DIR}/lib")
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY_${cfg} "${CMAKE_BINARY_DIR}/lib")
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${cfg} "${CMAKE_BINARY_DIR}/bin")
endforeach()

find_package(Threads REQUIRED)

set(LOGGER_SOURCES
    src/utils/logger.c
    src/utils/logcfg.c
    src/utils/timer.c
    src/utils/sink_syslog.c)

# Settings shared by the static and the shared library.
function(logger_configure_library tgt)
    target_include_directories(${tgt}
        PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
            $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/Logger>)
    target_link_libraries(${tgt} PUBLIC Threads::Threads)
    if(MSVC)
        target_compile_options(${tgt} PRIVATE /W3)
        target_compile_definitions(${tgt} PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE)
    else()
        target_compile_options(${tgt} PRIVATE -Wall -Wextra)
    endif()
endfunction()

# ---------------------------------------------------------------------------
# Static library: Logger::Logger (unchanged name for existing users)
# ---------------------------------------------------------------------------
add_library(Logger STATIC ${LOGGER_SOURCES})
add_library(Logger::Logger ALIAS Logger)
logger_configure_library(Logger)
set_target_properties(Logger PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(WIN32 AND LOGGER_BUILD_SHARED)
    # The import library of the DLL is also called Logger.lib; keep names apart.
    set_target_properties(Logger PROPERTIES OUTPUT_NAME Logger_static)
endif()

# ---------------------------------------------------------------------------
# Shared library: Logger::LoggerShared
# ---------------------------------------------------------------------------
if(LOGGER_BUILD_SHARED)
    add_library(LoggerShared SHARED ${LOGGER_SOURCES})
    add_library(Logger::LoggerShared ALIAS LoggerShared)
    logger_configure_library(LoggerShared)
    set_target_properties(LoggerShared PROPERTIES
        OUTPUT_NAME Logger
        VERSION ${PROJECT_VERSION}
        SOVERSION ${PROJECT_VERSION_MAJOR}
        C_VISIBILITY_PRESET hidden)
    # LOGGER_BUILD_SHARED: export the API (dllexport on Windows).
    # LOGGER_SHARED: consumers of the DLL import it (dllimport on Windows).
    target_compile_definitions(LoggerShared
        PRIVATE LOGGER_BUILD_SHARED
        INTERFACE LOGGER_SHARED)
endif()

# ---------------------------------------------------------------------------
# Sample programs (test/sample) - use the library the same way a consumer would
# ---------------------------------------------------------------------------
add_executable(LoggerSample test/sample/main.c)
target_link_libraries(LoggerSample PRIVATE Logger::Logger)
if(MSVC)
    target_compile_options(LoggerSample PRIVATE /W3)
else()
    target_compile_options(LoggerSample PRIVATE -Wall -Wextra)
endif()

if(LOGGER_BUILD_SHARED)
    add_executable(LoggerSampleShared test/sample/main.c)
    target_link_libraries(LoggerSampleShared PRIVATE Logger::LoggerShared)
    if(MSVC)
        target_compile_options(LoggerSampleShared PRIVATE /W3)
    else()
        target_compile_options(LoggerSampleShared PRIVATE -Wall -Wextra)
    endif()
endif()

# The sample reads logconfig.conf from its working directory (bin). The log
# directory is NOT created here: the logger creates it at launch, and the tests
# check that.
file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/configs/logconfig.conf"
     DESTINATION "${CMAKE_BINARY_DIR}/bin")

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(BUILD_TESTING)
    add_executable(LoggerReloadTest test/reload/reload_test.c)
    target_link_libraries(LoggerReloadTest PRIVATE Logger::Logger)
    add_executable(LoggerRuntimeTest test/runtime/runtime_test.c)
    target_link_libraries(LoggerRuntimeTest PRIVATE Logger::Logger)

    add_test(NAME logger_sample_runs
        COMMAND $<TARGET_FILE:LoggerSample> --once
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

    add_test(NAME logger_sample_writes_log
        COMMAND ${CMAKE_COMMAND}
                -DLOG_FILE=${CMAKE_BINARY_DIR}/bin/logs/output_logs.log
                -P ${CMAKE_CURRENT_SOURCE_DIR}/test/check_log.cmake)
    set_tests_properties(logger_sample_writes_log PROPERTIES DEPENDS logger_sample_runs)

    add_test(NAME logger_reload_at_runtime
        COMMAND $<TARGET_FILE:LoggerReloadTest>
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

    add_test(NAME logger_runtime_features
        COMMAND $<TARGET_FILE:LoggerRuntimeTest>
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

    if(LOGGER_BUILD_SHARED)
        add_test(NAME logger_shared_sample_runs
            COMMAND $<TARGET_FILE:LoggerSampleShared> --once
            WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    endif()
endif()

# ---------------------------------------------------------------------------
# Install and package config, so other projects can do:
#     find_package(Logger REQUIRED)
#     target_link_libraries(my_app PRIVATE Logger::Logger)     # static
#     target_link_libraries(my_app PRIVATE Logger::LoggerShared) # shared
# ---------------------------------------------------------------------------
install(TARGETS Logger
    EXPORT LoggerTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})

if(LOGGER_BUILD_SHARED)
    install(TARGETS LoggerShared
        EXPORT LoggerTargets
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

install(TARGETS LoggerSample
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

install(DIRECTORY include/
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/Logger
    FILES_MATCHING PATTERN "*.h")

install(FILES configs/logconfig.conf
    DESTINATION ${CMAKE_INSTALL_DATADIR}/Logger)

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
