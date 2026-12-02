/*
 * logger.h
 *
 * Public API of the Logger library.
 *
 * Levels are ordered: a message is printed when its level is less than or
 * equal to the configured level (LOG_OFF prints nothing).
 *
 * The configured level, outputs, file path, rotation and reload behaviour
 * come from a configuration file (see configs/logconfig.conf) and can be
 * changed while the application runs, without rebuilding or restarting.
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

/*
** Initialisation and configuration.
*/

/* Legacy setup: file output at a fixed level, no configuration file.
** Returns 0 on success, -1 if the file cannot be opened. */
LOGGER_API int	logger_init(int level, const char *log_file);

/* Configure the logger from a file and watch it for changes.
** Returns 0 on success, -1 if the file cannot be read. */
LOGGER_API int	logger_init_from_config(const char *config_file);

/* Re-read the configuration file now. Returns 0 on success, -1 on error
** (including when the logger was not initialised from a configuration file). */
LOGGER_API int	logger_reload(void);

/* Change the level at runtime. The next reload from the file overrides it. */
LOGGER_API void	logger_set_level(int level);
LOGGER_API int	logger_get_level(void);

LOGGER_API int	logger_close(void);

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

#define log_fatal(...)	logger_write(LOG_FATAL, __FILENAME__, __LINE__, __VA_ARGS__)
#define log_error(...)	logger_write(LOG_ERROR, __FILENAME__, __LINE__, __VA_ARGS__)
#define log_warn(...)	logger_write(LOG_WARN,  __FILENAME__, __LINE__, __VA_ARGS__)
#define log_info(...)	logger_write(LOG_INFO,  __FILENAME__, __LINE__, __VA_ARGS__)
#define log_debug(...)	logger_write(LOG_DEBUG, __FILENAME__, __LINE__, __VA_ARGS__)
#define log_trace(...)	logger_write(LOG_TRACE, __FILENAME__, __LINE__, __VA_ARGS__)

/* Backward compatible alias. Note: this name shadows math.h's log() if you
** include <math.h> after this header. */
#define log(...)	log_debug(__VA_ARGS__)

#endif /* LOGGER_H_ */
