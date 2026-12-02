/*
 * logger.h
 *
 * Public API of the Logger library.
 *
 * Levels are ordered: a message is printed when its level is less than or
 * equal to the configured level (LOG_OFF prints nothing). A per-module
 * override (level.<module> in the configuration file) can change the level
 * for one source file.
 *
 * Outputs, format, file path, rotation, reload and async behaviour come from
 * a configuration file and can be changed while the application runs.
 */

#ifndef LOGGER_H_
#define LOGGER_H_

#include <timer.h>

/* Symbol export control: the shared library exports only LOGGER_API symbols. */
#if defined(_WIN32)
# if defined(LOGGER_BUILD_SHARED)
#  define LOGGER_API __declspec(dllexport)
# elif defined(LOGGER_SHARED)
#  define LOGGER_API __declspec(dllimport)
# else
#  define LOGGER_API
# endif
#elif defined(__GNUC__) && __GNUC__ >= 4
# define LOGGER_API __attribute__((visibility("default")))
#else
# define LOGGER_API
#endif

/* Log levels. */
#define LOG_OFF		0
#define LOG_FATAL	1
#define LOG_ERROR	2
#define LOG_WARN	3
#define LOG_INFO	4
#define LOG_DEBUG	5
#define LOG_TRACE	6

#define LOG_FILE_PATH "logs/output_logs.log"

/* Environment variable naming the configuration file (used when no path is passed). */
#define LOGGER_CONFIG_ENV "LOGGER_CONFIG"

/*
** Initialisation and configuration.
*/

/* Legacy setup: file output at a fixed level, no configuration file.
** Creates the log directory and file if needed; appends to an existing file.
** Returns 0 on success, -1 if the file cannot be opened. */
LOGGER_API int	logger_init(int level, const char *log_file);

/* Configure the logger from a file and watch it for changes. If config_file
** is NULL, $LOGGER_CONFIG is used, then "logconfig.conf". Creates the log
** directory and file if needed; appends to an existing file.
** Returns 0 on success, -1 if the configuration or the log file cannot be used. */
LOGGER_API int	logger_init_from_config(const char *config_file);

/* Re-read the configuration file now. Returns 0 on success, -1 on error
** (including when the logger was not initialised from a configuration file). */
LOGGER_API int	logger_reload(void);

/* Change the global level at runtime. The next reload from the file replaces it. */
LOGGER_API void	logger_set_level(int level);
LOGGER_API int	logger_get_level(void);

/* Stops the async writer (if any), flushes the file and closes the logger. */
LOGGER_API int	logger_close(void);

/* Call periodically from normal application code (never from a signal handler).
** Handles a pending SIGHUP (reload) or SIGINT/SIGTERM (session closed).
** Returns 1 when a termination signal was handled, otherwise 0. */
LOGGER_API int	logger_process_pending_signal(void);

/*
** Writing messages.
*/

LOGGER_API void	logger_write(int level, const char *file, int line,
				const char *fmt, ...);

/* Deprecated: kept for source compatibility. The fd is ignored; the message
** is written to the configured outputs at DEBUG level. */
LOGGER_API void	logger_msg(int fd, const char *file, int line,
				const char *fmt, ...);

/*
** Macros. LOGGER_COMPILE_LEVEL removes the calls above that level at compile
** time (their arguments are not evaluated). Default: everything is compiled.
** Example: -DLOGGER_COMPILE_LEVEL=LOG_INFO for a release build.
*/
#ifndef LOGGER_COMPILE_LEVEL
# define LOGGER_COMPILE_LEVEL LOG_TRACE
#endif

#if LOGGER_COMPILE_LEVEL >= LOG_FATAL
# define log_fatal(...)	logger_write(LOG_FATAL, __FILENAME__, __LINE__, __VA_ARGS__)
#else
# define log_fatal(...)	((void)0)
#endif

#if LOGGER_COMPILE_LEVEL >= LOG_ERROR
# define log_error(...)	logger_write(LOG_ERROR, __FILENAME__, __LINE__, __VA_ARGS__)
#else
# define log_error(...)	((void)0)
#endif

#if LOGGER_COMPILE_LEVEL >= LOG_WARN
# define log_warn(...)	logger_write(LOG_WARN, __FILENAME__, __LINE__, __VA_ARGS__)
#else
# define log_warn(...)	((void)0)
#endif

#if LOGGER_COMPILE_LEVEL >= LOG_INFO
# define log_info(...)	logger_write(LOG_INFO, __FILENAME__, __LINE__, __VA_ARGS__)
#else
# define log_info(...)	((void)0)
#endif

#if LOGGER_COMPILE_LEVEL >= LOG_DEBUG
# define log_debug(...)	logger_write(LOG_DEBUG, __FILENAME__, __LINE__, __VA_ARGS__)
#else
# define log_debug(...)	((void)0)
#endif

#if LOGGER_COMPILE_LEVEL >= LOG_TRACE
# define log_trace(...)	logger_write(LOG_TRACE, __FILENAME__, __LINE__, __VA_ARGS__)
#else
# define log_trace(...)	((void)0)
#endif

/* Old name for log_debug(). Opt-in, because the name shadows math.h's log()
** when both headers are included. Define LOGGER_LEGACY_LOG_MACRO to enable it. */
#ifdef LOGGER_LEGACY_LOG_MACRO
# define log(...)	log_debug(__VA_ARGS__)
#endif

#endif /* LOGGER_H_ */
