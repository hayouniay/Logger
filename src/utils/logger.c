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
#include <string.h>
#include <time.h>
#include <sys/stat.h>

#ifdef _WIN32
# ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
# endif
# ifndef NOMINMAX
#  define NOMINMAX
# endif
# include <windows.h>
static SRWLOCK g_lock = SRWLOCK_INIT;
# define LOCK()		AcquireSRWLockExclusive(&g_lock)
# define UNLOCK()	ReleaseSRWLockExclusive(&g_lock)
#else
# include <pthread.h>
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
# define LOCK()		pthread_mutex_lock(&g_lock)
# define UNLOCK()	pthread_mutex_unlock(&g_lock)
#endif

#include <logger.h>
#include "logcfg.h"

static struct {
	int			initialized;
	logcfg_t	cfg;
	int			has_config;			/* 1 when set up from a config file */
	char		config_path[LOGGER_PATH_MAX];
	time_t		last_check;			/* last automatic check of the file */
	time_t		stamp_mtime;		/* file state at the last load */
	long long	stamp_size;
	int			fd;					/* log file descriptor, -1 when closed */
	long long	cur_size;			/* bytes in the current log file */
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

/* file -> file.1 -> file.2 ... file.N (the oldest is dropped). */
static void rotate_locked(void)
{
	char from[LOGGER_PATH_MAX + 16];
	char to[LOGGER_PATH_MAX + 16];
	int i, n = g.cfg.max_backup_files;

	close_file_locked();
	if (n <= 0) {
		remove(g.cfg.file);
	} else {
		snprintf(to, sizeof to, "%s.%d", g.cfg.file, n);
		remove(to);
		for (i = n - 1; i >= 1; i--) {
			snprintf(from, sizeof from, "%s.%d", g.cfg.file, i);
			snprintf(to, sizeof to, "%s.%d", g.cfg.file, i + 1);
			rename(from, to);	/* may not exist yet: ignore errors */
		}
		snprintf(to, sizeof to, "%s.1", g.cfg.file);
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
				g.cur_size + (long long)len > g.cfg.max_file_size)
			rotate_locked();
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
	g.stamp_mtime = mtime;
	g.stamp_size = size;
	if (logcfg_load(g.config_path, &next) < 0)
		return -1;

	if (strcmp(g.cfg.file, next.file) != 0 || !next.to_file)
		close_file_locked();
	g.cfg = next;
	if (g.cfg.to_file)
		open_file_locked();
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
	case LOG_FATAL: return "FATAL";
	case LOG_ERROR: return "ERROR";
	case LOG_WARN:  return "WARNING";
	case LOG_INFO:  return "INFO";
	case LOG_DEBUG: return "DEBUG";
	case LOG_TRACE: return "TRACE";
	default:        return "OFF";
	}
}

static void write_locked(int level, const char *file, int line,
		const char *fmt, va_list ap)
{
	char *msg = NULL, *out = NULL, *t;
	char fname[24];
	size_t len;

	if (!g.initialized || level <= LOG_OFF || level > g.cfg.level)
		return;

	/* Keep the last 19 characters of long paths, marked with '+'. */
	len = strlen(file);
	if (len >= 20)
		snprintf(fname, sizeof fname, "+%s", file + len - 19);
	else
		snprintf(fname, sizeof fname, "%s", file);

	t = logger_get_time();
	if (compat_vasprintf(&msg, fmt, ap) < 0)
		msg = NULL;
	if (compat_asprintf(&out, "[%s] [%s] [%s: %3d]- %s\n",
			t ? t : "--:--:--", level_name(level), fname, line,
			msg ? msg : "") >= 0)
		emit_locked(out, strlen(out));

	free(out);
	free(msg);
	free(t);
}

static void marker_locked(const char *text)
{
	if (g.cfg.level != LOG_OFF)
		emit_locked(text, strlen(text));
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
		snprintf(g.cfg.file, sizeof g.cfg.file, "%s", log_file);
	g.cfg.to_file = 1;
	g.cfg.to_console = 0;
	g.cfg.reload_interval = 0;
	g.has_config = 0;

	ret = open_file_locked();
	g.initialized = (ret == 0);
	if (ret == 0)
		marker_locked("\n>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>> NEW INSTANCE OF THE APPLICATION\n");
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
	snprintf(g.config_path, sizeof g.config_path, "%s", config_file);
	g.has_config = 1;
	g.stamp_mtime = mtime;
	g.stamp_size = size;
	g.last_check = time(NULL);
	g.initialized = 1;
	if (g.cfg.to_file && open_file_locked() < 0)
		fprintf(stderr, "logger: cannot open log file '%s'\n", g.cfg.file);
	marker_locked("\n>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>> NEW INSTANCE OF THE APPLICATION\n");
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
	LOCK();
	if (g.initialized)
		marker_locked("END OF THE APPLICATION INSTANCE\n<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<\n");
	close_file_locked();
	g.initialized = 0;
	g.has_config = 0;
	UNLOCK();
	return 0;
}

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
