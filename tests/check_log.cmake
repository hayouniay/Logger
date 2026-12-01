# Verifies that the Logger application wrote the expected lines to its log file.
#
# Usage: cmake -DLOG_FILE=<path/to/output_logs.log> -P check_log.cmake

if(NOT DEFINED LOG_FILE)
  message(FATAL_ERROR "LOG_FILE is not set")
endif()

if(NOT EXISTS "${LOG_FILE}")
  message(FATAL_ERROR "Log file was not created: ${LOG_FILE}")
endif()

file(READ "${LOG_FILE}" LOG_CONTENT)

if(NOT LOG_CONTENT MATCHES "NEW INSTANCE OF THE APPLICATION")
  message(FATAL_ERROR "Log is missing the instance start marker")
endif()

if(NOT LOG_CONTENT MATCHES "debug message")
  message(FATAL_ERROR "Log is missing the expected 'debug message' entries")
endif()

message(STATUS "Log file check passed: ${LOG_FILE}")
