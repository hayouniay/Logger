
/*
 * logger.c
 *
 *  Created on: Nov 5, 2022
 *      Author: hayouniaymen
 *
 * Runtime-configurable logger. All state is guarded by one mutex, so the
 * functions are safe to call from several threads.
 */

#ifndef _GNU_SOURCE
# define _GNU_SOURCE
#endif

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include <signal.h>
#include <errno.h>

#ifdef _WIN32
# ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
# endif
# ifndef NOMINMAX
#  define NOMINMAX
# endif
# include <windows.h>
# include <process.h>

static SRWLOCK g_lock = SRWLOCK_INIT;
# define LOCK()				AcquireSRWLockExclusive(&g_lock)
# define UNLOCK()			ReleaseSRWLockExclusive(&g_lock)
# define LOGGER_GET_PID() 	((unsigned long long)_getpid())

#else
# include <pthread.h>
# include <unistd.h>
# include <fcntl.h>

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
# define LOCK()				pthread_mutex_lock(&g_lock)
# define UNLOCK()			pthread_mutex_unlock(&g_lock)
# define LOGGER_GET_PID() 	((unsigned long long)getpid())

static volatile sig_atomic_t g_pending_signal = 0;

static void logger_signal_handler(int signum)
{
    g_pending_signal = signum;
}

static void logger_install_signal_handlers(void)
{
    struct sigaction sa;

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = logger_signal_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;

    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
}
#endif

#include <logger.h>
#include "logcfg.h"

/* ---------------------------------------------------------------------------
 * Logger state
 * ------------------------------------------------------------------------- */

static struct {
	int         initialized;
	logcfg_t    cfg;
	int         has_config;
	char        config_path[LOGGER_PATH_MAX];
	time_t      last_check;
	time_t      stamp_mtime;
	long long   stamp_size;
	int         fd;
	long long   cur_size;
} g = { 0, { 0 }, 0, "", 0, 0, 0, -1, 0 };

/* ---------------------------------------------------------------------------
 * File handling (all functions below expect the lock to be held)
 * ------------------------------------------------------------------------- */

static void stamp_of(const char *path, time_t *mtime, long long *size)
{
	struct stat st;

	if (stat(path, &st) == 0) {
		*mtime = st.st_mtime;
		*size = (long long)st.st_size;
	} else {
		*mtime = 0;
		*size = -1;
	}
}

static int open_file_locked(void)
{
	struct stat st;

	if (g.fd >= 0)
		return 0;
	g.fd = compat_open(g.cfg.file, O_WRONLY | O_APPEND | O_CREAT, 0644);
	if (g.fd < 0)
		return -1;
	g.cur_size = (fstat(g.fd, &st) == 0) ? (long long)st.st_size : 0;
	return 0;
}

static void close_file_locked(void)
{
	if (g.fd >= 0)
		compat_close(g.fd);
	g.fd = -1;
	g.cur_size = 0;
}

/* Synchronize pending file data to storage. */
static int sync_file_locked(void)
{
	if (g.fd < 0)
		return -1;

#ifdef _WIN32
	return _commit(g.fd);
#else
	return fsync(g.fd);
#endif
}

/* file -> file.1 -> file.2 ... file.N */
static void rotate_locked(void)
{
	char from[LOGGER_PATH_MAX + 16];
	char to[LOGGER_PATH_MAX + 16];
	int i;
	int n = g.cfg.max_backup_files;

	close_file_locked();
	if (n <= 0) {
		remove(g.cfg.file);
	} else {
		snprintf(to, sizeof(to), "%s.%d", g.cfg.file, n);
		remove(to);
		for (i = n - 1; i >= 1; --i) {
			snprintf(from, sizeof(from), "%s.%d", g.cfg.file, i);
			snprintf(to, sizeof(to), "%s.%d", g.cfg.file, i + 1);
			rename(from, to);
		}
		snprintf(to, sizeof(to), "%s.1", g.cfg.file);
		remove(to);
		rename(g.cfg.file, to);
	}
	open_file_locked();
}

static void emit_locked(const char *line, size_t len)
{
	if (g.cfg.to_console) {
		FILE *out = g.cfg.console_stdout ? stdout : stderr;

		fwrite(line, 1, len, out);
		fflush(out);
	}
	if (g.cfg.to_file) {
		if (g.cfg.max_file_size > 0 && g.cur_size > 0 &&
				g.cur_size + (long long)len > g.cfg.max_file_size) {
			rotate_locked();
		}
		if (g.fd >= 0 && compat_write(g.fd, line, len) >= 0)
			g.cur_size += (long long)len;
	}
}

/* ---------------------------------------------------------------------------
 * Configuration reload
 * ------------------------------------------------------------------------- */

/* Re-reads the configuration file. With force = 0 the file is only parsed
** when its modification time or size changed. Returns 1 when settings were
** re-read, 0 when nothing changed, -1 on error (current settings are kept). */
static int reload_locked(int force)
{
	time_t mtime;
	long long size;
	logcfg_t next;

	if (!g.has_config)
		return -1;
	stamp_of(g.config_path, &mtime, &size);
	if (size < 0)
		return -1;
	if (!force && mtime == g.stamp_mtime && size == g.stamp_size)
		return 0;

	logcfg_defaults(&next);
	if (logcfg_load(g.config_path, &next) < 0)
		return -1;

	g.stamp_mtime = mtime;
	g.stamp_size = size;

	if (strcmp(g.cfg.file, next.file) != 0 || !next.to_file)
		close_file_locked();
	g.cfg = next;

	if (g.cfg.to_file && open_file_locked() < 0)
		return -1;

	return 1;
}

/* Called before each message: checks the file at most every reload_interval
** seconds, so an edit takes effect without restarting the application. */
static void auto_reload_locked(void)
{
	time_t now;

	if (!g.has_config || g.cfg.reload_interval <= 0)
		return;
	now = time(NULL);
	if (now - g.last_check < g.cfg.reload_interval)
		return;
	g.last_check = now;
	reload_locked(0);
}

/* ---------------------------------------------------------------------------
 * Message formatting
 * ------------------------------------------------------------------------- */

static const char *level_name(int level)
{
	switch (level) {
	case LOG_FATAL: return "critical";
	case LOG_ERROR: return "error";
	case LOG_WARN:  return "warning";
	case LOG_INFO:  return "info";
	case LOG_DEBUG: return "debug";
	case LOG_TRACE: return "trace";
	default:        return "off";
	}
}

static void write_locked(int level, const char *file, int line,
		const char *fmt, va_list ap)
{
	char *msg = NULL;
	char *out = NULL;
	const char *base;
	char fname[32];
	char timestamp[64];
	size_t len;
	struct timespec ts;
	struct tm tm_now;
	struct tm *tm_ptr;
	long microseconds;

	if (!g.initialized || level <= LOG_OFF || level > g.cfg.level)
		return;

	base = strrchr(file, '/');

#ifdef _WIN32
    {
		const char *backslash = strrchr(file, '\\');
		if (backslash != NULL && (base == NULL || backslash > base))
			base = backslash;
	}
#endif

	base = base ? base + 1 : file;
	len = strlen(base);

	if (len >= sizeof(fname)) {
		snprintf(fname, sizeof(fname), "%s", base + len - (sizeof(fname) - 1));
	} else {
		snprintf(fname, sizeof(fname), "%s", base);
	}

#ifdef _WIN32
	{
		FILETIME ft;
		ULARGE_INTEGER ticks;
        GetSystemTimeAsFileTime(&ft);

		ticks.LowPart = ft.dwLowDateTime;
		ticks.HighPart = ft.dwHighDateTime;
		ticks.QuadPart -= 116444736000000000ULL;

		ts.tv_sec = (time_t)(ticks.QuadPart / 10000000ULL);
		ts.tv_nsec = (long)((ticks.QuadPart % 10000000ULL) * 100);
	}
#else
	if (clock_gettime(CLOCK_REALTIME, &ts) != 0) {
		ts.tv_sec = time(NULL);
		ts.tv_nsec = 0;
	}
#endif

	tm_ptr = localtime(&ts.tv_sec);

	if (tm_ptr != NULL) {
		tm_now = *tm_ptr;
		microseconds = ts.tv_nsec / 1000;
		snprintf(timestamp, sizeof(timestamp), "%04d-%02d-%02d %02d:%02d:%02d.%06ld",
				 tm_now.tm_year + 1900,
				 tm_now.tm_mon + 1,
				 tm_now.tm_mday,
				 tm_now.tm_hour,
				 tm_now.tm_min,
				 tm_now.tm_sec,
				 microseconds);
	} else {
		snprintf(timestamp, sizeof(timestamp),"0000-00-00 00:00:00.000000");
	}

	if (compat_vasprintf(&msg, fmt, ap) < 0)
		msg = NULL;

	if (compat_asprintf(&out, "[%s | %-9s | P.%-5llu | %-31s | %4d | %s\n",
			 timestamp, level_name(level), LOGGER_GET_PID(), fname, line, msg ? msg : "") >= 0) {
		emit_locked(out, strlen(out));
	}

	free(out);
	free(msg);
}

/* Session messages use the regular formatter. */
static void session_log_locked(int level, const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	write_locked(level, __FILE__, __LINE__, fmt, ap);
	va_end(ap);
}

static void session_start_locked(void)
{
	session_log_locked(LOG_FATAL, "=====================================================");
    session_log_locked(LOG_INFO, "Started log file \"%s\"", g.cfg.file);
}

static void session_end_locked(void)
{
    session_log_locked(LOG_INFO, "Ended log file \"%s\"", g.cfg.file);
    session_log_locked(LOG_FATAL, "=====================================================");
}

/* ---------------------------------------------------------------------------
 * Public API
 * ------------------------------------------------------------------------- */

int logger_init(int level, const char *log_file)
{
	int ret;

	LOCK();
	close_file_locked();
	logcfg_defaults(&g.cfg);
	g.cfg.level = (level >= LOG_OFF && level <= LOG_TRACE) ? level : LOG_OFF;
	if (log_file != NULL)
		snprintf(g.cfg.file, sizeof(g.cfg.file), "%s", log_file);
	g.cfg.to_file = 1;
	g.cfg.to_console = 0;
	g.cfg.reload_interval = 0;
	g.has_config = 0;

	ret = open_file_locked();
	g.initialized = (ret == 0);

#ifndef _WIN32
	if (ret == 0) {
		g_pending_signal = 0;
		logger_install_signal_handlers();
	}
#endif

	if (ret == 0)
		session_start_locked();

	UNLOCK();
	return ret;
}

int logger_init_from_config(const char *config_file)
{
	logcfg_t next;
	time_t mtime;
	long long size;

	if (config_file == NULL)
		return -1;
	logcfg_defaults(&next);
	/* Take the file state before reading, so an edit made while we read
	** is picked up by the next check instead of being missed. */
	stamp_of(config_file, &mtime, &size);
	if (logcfg_load(config_file, &next) < 0) {
		fprintf(stderr, "logger: cannot open config file '%s'\n", config_file);
		return -1;
	}

	LOCK();
	close_file_locked();
	g.cfg = next;

	snprintf(g.config_path, sizeof(g.config_path), "%s", config_file);

	g.has_config = 1;
	g.stamp_mtime = mtime;
	g.stamp_size = size;
	g.last_check = time(NULL);
	g.initialized = 1;

	if (g.cfg.to_file && open_file_locked() < 0) {
		g.initialized = 0;

		fprintf(stderr, "logger: cannot open log file '%s'\n", g.cfg.file);

		UNLOCK();
		return -1;
	}

#ifndef _WIN32
	g_pending_signal = 0;
	logger_install_signal_handlers();
#endif

	session_start_locked();
	UNLOCK();
	return 0;
}

int logger_reload(void)
{
	int ret;

	LOCK();
	ret = reload_locked(1);
	UNLOCK();
	return ret == 1 ? 0 : -1;
}

void logger_set_level(int level)
{
	LOCK();
	if (level >= LOG_OFF && level <= LOG_TRACE)
		g.cfg.level = level;
	UNLOCK();
}

int logger_get_level(void)
{
	int level;

	LOCK();
	level = g.cfg.level;
	UNLOCK();
	return level;
}

int logger_close(void)
{
	int sync_result = 0;

	LOCK();

	if (g.initialized) {
		session_end_locked();

		if (g.cfg.to_file && g.fd >= 0)
			sync_result = sync_file_locked();

		close_file_locked();

		g.initialized = 0;
		g.has_config = 0;
	}

	UNLOCK();

	return sync_result == 0 ? 0 : -1;
}

#ifndef _WIN32
/*
 * Call periodically from normal application execution.
 * Never call this function from a signal handler.
 *
 * Returns 1 if a pending signal was handled, otherwise 0.
 */
int logger_process_pending_signal(void)
{
	sig_atomic_t signum;
	const char *name = "UNKNOWN";
	int sync_result = 0;

	LOCK();
	signum = g_pending_signal;

	if (signum == 0 || !g.initialized) {
		UNLOCK();
		return 0;
	}

	g_pending_signal = 0;

	switch (signum) {
	case SIGINT:  name = "SIGINT";  break;
	case SIGTERM: name = "SIGTERM"; break;
#ifdef SIGHUP
	case SIGHUP:  name = "SIGHUP";  break;
#endif
#ifdef SIGQUIT
	case SIGQUIT: name = "SIGQUIT"; break;
#endif
	}

    /*
     * Write the termination reason first.
     * Then synchronize it to storage before reporting success.
     */
	session_log_locked(LOG_FATAL, "Session terminated by signal %d (%s).", (int)signum, name);

	if (g.cfg.to_file && g.fd >= 0)
		sync_result = sync_file_locked();

    if (sync_result == 0) {
		session_log_locked(LOG_INFO, "Log saved.");
		session_end_locked();

		if (g.cfg.to_file && g.fd >= 0)
			sync_result = sync_file_locked();
	} else {
		session_log_locked(LOG_ERROR, "Failed to synchronize log file: %s", strerror(errno));
		session_end_locked();
	}

	close_file_locked();
	g.initialized = 0;
	g.has_config = 0;
	UNLOCK();
	return 1;
}
#endif

void logger_write(int level, const char *file, int line, const char *fmt, ...)
{
	va_list ap;

	LOCK();
	auto_reload_locked();
	va_start(ap, fmt);
	write_locked(level, file, line, fmt, ap);
	va_end(ap);
	UNLOCK();
}

void logger_msg(int fd, const char *file, int line, const char *fmt, ...)
{
	va_list ap;

	(void)fd;
	LOCK();
	auto_reload_locked();
	va_start(ap, fmt);
	write_locked(LOG_DEBUG, file, line, fmt, ap);
	va_end(ap);
	UNLOCK();
}
