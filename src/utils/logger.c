/*
 * logger.c
 *
 *  Created on: Nov 5, 2022
 *      Author: hayouniaymen
 *
 * Runtime-configurable logger.
 *
 * Locking:
 *   g_lock  guards all state (configuration, file, outputs) and formatting.
 *   q_lock  guards the async queue only. The worker never takes g_lock while
 *           holding q_lock, and producers never wait on the worker while
 *           holding g_lock, so the two cannot deadlock.
 */

#ifndef _GNU_SOURCE
# define _GNU_SOURCE
#endif

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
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
# include <direct.h>
# include <process.h>

static SRWLOCK g_lock = SRWLOCK_INIT;
static SRWLOCK q_lock = SRWLOCK_INIT;
static CONDITION_VARIABLE q_cond = CONDITION_VARIABLE_INIT;
# define LOCK()			AcquireSRWLockExclusive(&g_lock)
# define UNLOCK()		ReleaseSRWLockExclusive(&g_lock)
# define QLOCK()		AcquireSRWLockExclusive(&q_lock)
# define QUNLOCK()		ReleaseSRWLockExclusive(&q_lock)
# define QWAIT()		SleepConditionVariableSRW(&q_cond, &q_lock, INFINITE, 0)
# define QSIGNAL()		WakeConditionVariable(&q_cond)
# define QBROADCAST()	WakeAllConditionVariable(&q_cond)
# define LOGGER_GET_PID() ((unsigned long long)_getpid())

#else
# include <pthread.h>
# include <signal.h>
# include <unistd.h>
# include <fcntl.h>

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t q_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t q_cond = PTHREAD_COND_INITIALIZER;
# define LOCK()			pthread_mutex_lock(&g_lock)
# define UNLOCK()		pthread_mutex_unlock(&g_lock)
# define QLOCK()		pthread_mutex_lock(&q_lock)
# define QUNLOCK()		pthread_mutex_unlock(&q_lock)
# define QWAIT()		pthread_cond_wait(&q_cond, &q_lock)
# define QSIGNAL()		pthread_cond_signal(&q_cond)
# define QBROADCAST()	pthread_cond_broadcast(&q_cond)
# define LOGGER_GET_PID() ((unsigned long long)getpid())

/* Written by the signal handler, read in normal context under g_lock. */
static volatile sig_atomic_t g_pending_signal = 0;

static void logger_signal_handler(int signum)
{
	g_pending_signal = signum;
}

static void install_handler(int signum)
{
	struct sigaction sa;

	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = logger_signal_handler;
	sigemptyset(&sa.sa_mask);
	sa.sa_flags = SA_RESTART;
	sigaction(signum, &sa, NULL);
}
#endif

#include <logger.h>
#include "logcfg.h"
#include "sink_syslog.h"

/* ---------------------------------------------------------------------------
 * State
 * ------------------------------------------------------------------------- */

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
	int			file_day;			/* day key of the current log file */
	int			worker_running;		/* async writer thread is active */
} g = { 0, { 0 }, 0, "", 0, 0, 0, -1, 0, 0, 0 };

/* Async queue. */
typedef struct record {
	struct record	*next;
	int				level;
	char			*line;			/* formatted for file and console */
	char			*sys;			/* formatted for syslog */
} record_t;

static record_t *q_head = NULL, *q_tail = NULL;
static int q_count = 0;
static int q_dropped = 0;
static int q_running = 0;

/* ---------------------------------------------------------------------------
 * Thread helpers
 * ------------------------------------------------------------------------- */

static void worker_main(void);

#ifdef _WIN32
static HANDLE g_thread = NULL;

static DWORD WINAPI thread_entry(LPVOID arg)
{
	(void)arg;
	worker_main();
	return 0;
}

static int thread_start(void)
{
	g_thread = CreateThread(NULL, 0, thread_entry, NULL, 0, NULL);
	return g_thread != NULL ? 0 : -1;
}

static void thread_join(void)
{
	if (g_thread != NULL) {
		WaitForSingleObject(g_thread, INFINITE);
		CloseHandle(g_thread);
		g_thread = NULL;
	}
}
#else
static pthread_t g_thread;

static void *thread_entry(void *arg)
{
	(void)arg;
	worker_main();
	return NULL;
}

static int thread_start(void)
{
	return pthread_create(&g_thread, NULL, thread_entry, NULL) == 0 ? 0 : -1;
}

static void thread_join(void)
{
	pthread_join(g_thread, NULL);
}
#endif

/* ---------------------------------------------------------------------------
 * Small helpers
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

/* Name of the source file without its directories. */
static const char *basename_of(const char *file)
{
	const char *base = strrchr(file, '/');

#ifdef _WIN32
	{
		const char *backslash = strrchr(file, '\\');

		if (backslash != NULL && (base == NULL || backslash > base))
			base = backslash;
	}
#endif
	return base ? base + 1 : file;
}

/* Day key used by daily rotation: year * 1000 + day of year. */
static int day_key(time_t t)
{
	struct tm *tm_info = localtime(&t);

	if (tm_info == NULL)
		return 0;
	return (tm_info->tm_year + 1900) * 1000 + tm_info->tm_yday;
}

/* "yyyy-mm-dd hh:mm:ss.uuuuuu" in local time. */
static void format_timestamp(char *out, size_t size)
{
	struct timespec ts;
	struct tm *tm_ptr;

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
		snprintf(out, size, "%04d-%02d-%02d %02d:%02d:%02d.%06ld",
				tm_ptr->tm_year + 1900, tm_ptr->tm_mon + 1, tm_ptr->tm_mday,
				tm_ptr->tm_hour, tm_ptr->tm_min, tm_ptr->tm_sec,
				ts.tv_nsec / 1000);
	} else {
		snprintf(out, size, "0000-00-00 00:00:00.000000");
	}
}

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

/* Returns a malloc'ed copy of s with JSON escapes (without the quotes). */
static char *json_escape(const char *s)
{
	size_t n = 1;
	const char *p;
	char *out, *q;

	for (p = s; *p; p++)
		n += (*p == '"' || *p == '\\' || (unsigned char)*p < 0x20) ? 6 : 1;
	out = (char *)malloc(n);
	if (out == NULL)
		return NULL;
	q = out;
	for (p = s; *p; p++) {
		unsigned char c = (unsigned char)*p;

		switch (c) {
		case '"':  *q++ = '\\'; *q++ = '"'; break;
		case '\\': *q++ = '\\'; *q++ = '\\'; break;
		case '\n': *q++ = '\\'; *q++ = 'n'; break;
		case '\r': *q++ = '\\'; *q++ = 'r'; break;
		case '\t': *q++ = '\\'; *q++ = 't'; break;
		default:
			if (c < 0x20)
				q += sprintf(q, "\\u%04x", c);
			else
				*q++ = (char)c;
		}
	}
	*q = '\0';
	return out;
}

/* Effective level for a source file: a module override, or the global level.
** Caller holds g_lock. */
static int effective_level(const char *file)
{
	const char *base = basename_of(file);
	char stem[LOGGER_MODULE_MAX];
	const char *dot;
	int i;

	if (g.cfg.nmod == 0)
		return g.cfg.level;
	snprintf(stem, sizeof stem, "%s", base);
	dot = strrchr(stem, '.');
	if (dot != NULL)
		*(char *)dot = '\0';
	for (i = 0; i < g.cfg.nmod; i++) {
		if (strcmp(g.cfg.mod[i].name, base) == 0 ||
				strcmp(g.cfg.mod[i].name, stem) == 0)
			return g.cfg.mod[i].level;
	}
	return g.cfg.level;
}

/* ---------------------------------------------------------------------------
 * File handling (all functions below expect g_lock to be held)
 * ------------------------------------------------------------------------- */

/* Creates every missing directory of path (like mkdir -p, without the file).
** Returns 0 if the directories exist afterwards, -1 otherwise. */
static int ensure_parent_dirs(const char *path)
{
	char buf[LOGGER_PATH_MAX];
	char *p;
	char sep;

	snprintf(buf, sizeof buf, "%s", path);
	for (p = buf; *p; p++) {
		if (p == buf || (*p != '/' && *p != '\\'))
			continue;
		if (p[-1] == '/' || p[-1] == '\\' || p[-1] == ':')
			continue;
		sep = *p;
		*p = '\0';
#ifdef _WIN32
		if (_mkdir(buf) != 0 && errno != EEXIST) {
#else
		if (mkdir(buf, 0755) != 0 && errno != EEXIST) {
#endif
			*p = sep;
			return -1;
		}
		*p = sep;
	}
	return 0;
}

/* Opens the log file for appending, creating its directory and the file if
** they do not exist. An existing file is never truncated. */
static int open_file_locked(void)
{
	struct stat st;

	if (g.fd >= 0)
		return 0;
	if (ensure_parent_dirs(g.cfg.file) != 0)
		fprintf(stderr, "logger: cannot create the directory of '%s': %s\n",
				g.cfg.file, strerror(errno));
	g.fd = compat_open(g.cfg.file, O_WRONLY | O_APPEND | O_CREAT, 0644);
	if (g.fd < 0)
		return -1;
	if (fstat(g.fd, &st) == 0) {
		g.cur_size = (long long)st.st_size;
		/* An existing file keeps its date: content from an earlier day rotates first. */
		g.file_day = day_key(st.st_mtime);
	} else {
		g.cur_size = 0;
		g.file_day = day_key(time(NULL));
	}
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

/* file -> file.1 -> file.2 ... file.N (the oldest is dropped). */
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
			rename(from, to);	/* may not exist yet: ignore errors */
		}
		snprintf(to, sizeof(to), "%s.1", g.cfg.file);
		remove(to);
		rename(g.cfg.file, to);
	}
	open_file_locked();
}

/* Writes one formatted record to every enabled output. */
static void emit_record_locked(int level, const char *line, const char *sys)
{
	size_t len = strlen(line);

	if (g.cfg.to_console) {
		FILE *out = g.cfg.console_stdout ? stdout : stderr;

		fwrite(line, 1, len, out);
		fflush(out);
	}
	if (g.cfg.to_file) {
		if (g.cur_size > 0) {
			int today = g.cfg.rotate_daily ? day_key(time(NULL)) : g.file_day;

			if ((g.cfg.max_file_size > 0 &&
					g.cur_size + (long long)len > g.cfg.max_file_size) ||
					(g.cfg.rotate_daily && today != g.file_day))
				rotate_locked();
		} else if (g.cfg.rotate_daily) {
			g.file_day = day_key(time(NULL));
		}
		if (g.fd >= 0 && compat_write(g.fd, line, len) >= 0)
			g.cur_size += (long long)len;
	}
	if (g.cfg.to_syslog)
		sink_syslog_send(level, sys ? sys : line);
}

/* g.cfg lives in static storage, so the ident pointer stays valid. */
static void open_syslog_locked(void)
{
	sink_syslog_open(g.cfg.syslog_ident);
}

/* Installs the signal handlers: SIGINT and SIGTERM always, SIGHUP when the
** configuration asks for reloads on SIGHUP. */
static void install_signal_handlers_locked(void)
{
#ifndef _WIN32
	install_handler(SIGINT);
	install_handler(SIGTERM);
	if (g.cfg.reload_on_sighup)
		install_handler(SIGHUP);
#endif
}

/* ---------------------------------------------------------------------------
 * Async queue
 * ------------------------------------------------------------------------- */

/* Caller holds g_lock. Takes ownership of line and sys. */
static void enqueue_locked(int level, char *line, char *sys)
{
	record_t *r = (record_t *)malloc(sizeof *r);

	if (r == NULL) {
		free(line);
		free(sys);
		return;
	}
	r->next = NULL;
	r->level = level;
	r->line = line;
	r->sys = sys;

	QLOCK();
	if (q_count >= g.cfg.async_queue_size) {
		q_dropped++;
		QUNLOCK();
		free(line);
		free(sys);
		free(r);
		return;
	}
	if (q_tail)
		q_tail->next = r;
	else
		q_head = r;
	q_tail = r;
	q_count++;
	QSIGNAL();
	QUNLOCK();
}

static void free_list(record_t *p)
{
	while (p) {
		record_t *next = p->next;

		free(p->line);
		free(p->sys);
		free(p);
		p = next;
	}
}

/* Background writer: takes the whole queue, then writes it under g_lock. */
static void worker_main(void)
{
	for (;;) {
		record_t *list;
		int dropped;

		QLOCK();
		while (q_head == NULL && q_running)
			QWAIT();
		if (q_head == NULL && !q_running) {
			QUNLOCK();
			break;
		}
		list = q_head;
		q_head = q_tail = NULL;
		q_count = 0;
		dropped = q_dropped;
		q_dropped = 0;
		QUNLOCK();

		LOCK();
		if (dropped > 0) {
			char tbuf[64];
			char *note = NULL;

			format_timestamp(tbuf, sizeof tbuf);
			if (compat_asprintf(&note,
					"[%s | %-9s | P.%-5llu | %-31s | %4d | %d message(s) dropped, async queue full\n",
					tbuf, level_name(LOG_WARN), LOGGER_GET_PID(), "logger.c", 0,
					dropped) >= 0) {
				emit_record_locked(LOG_WARN, note, NULL);
				free(note);
			}
		}
		{
			record_t *p;

			for (p = list; p; p = p->next)
				emit_record_locked(p->level, p->line, p->sys);
		}
		UNLOCK();
		free_list(list);
	}
}

/* Caller holds g_lock. */
static void start_worker_locked(void)
{
	if (g.worker_running)
		return;
	QLOCK();
	q_running = 1;
	QUNLOCK();
	if (thread_start() != 0) {
		QLOCK();
		q_running = 0;
		QUNLOCK();
		fprintf(stderr, "logger: cannot start the async writer, writing synchronously\n");
		return;
	}
	g.worker_running = 1;
}

/* Stops the writer after it has written everything queued so far. Must be
** called WITHOUT g_lock held: the writer needs g_lock to finish. */
static void stop_worker(void)
{
	int was_running;

	LOCK();
	was_running = g.worker_running;
	g.worker_running = 0;
	UNLOCK();
	if (was_running) {
		QLOCK();
		q_running = 0;
		QBROADCAST();
		QUNLOCK();
		thread_join();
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
	if (g.cfg.to_syslog)
		open_syslog_locked();
	if (g.cfg.async)
		start_worker_locked();
	install_signal_handlers_locked();
	return 1;
}

/* Checked before each message: a pending SIGHUP reloads at once, and the file
** is checked at most every reload_interval seconds. */
static void auto_reload_locked(void)
{
	time_t now;

	if (!g.has_config)
		return;
#ifndef _WIN32
	if (g_pending_signal == SIGHUP) {
		g_pending_signal = 0;
		reload_locked(1);
		return;
	}
#endif
	if (g.cfg.reload_interval <= 0)
		return;
	now = time(NULL);
	if (now - g.last_check < g.cfg.reload_interval)
		return;
	g.last_check = now;
	reload_locked(0);
}

/* ---------------------------------------------------------------------------
 * Message formatting and dispatch
 * ------------------------------------------------------------------------- */

static void write_locked(int level, const char *file, int line,
		const char *fmt, va_list ap)
{
	char *msg = NULL;
	char *out = NULL;
	char *sys = NULL;
	char *esc_msg = NULL;
	char *esc_file = NULL;
	char fname[32];
	char timestamp[64];
	const char *base;
	size_t len;

	if (!g.initialized || level <= LOG_OFF || level > effective_level(file))
		return;

	/* Keep the last 31 characters of long file names. */
	base = basename_of(file);
	len = strlen(base);
	if (len >= sizeof(fname))
		snprintf(fname, sizeof(fname), "%s", base + len - (sizeof(fname) - 1));
	else
		snprintf(fname, sizeof(fname), "%s", base);

	if (compat_vasprintf(&msg, fmt, ap) < 0)
		msg = NULL;
	if (msg == NULL && compat_asprintf(&msg, "%s", "") < 0)
		return;

	format_timestamp(timestamp, sizeof timestamp);
	if (g.cfg.json) {
		esc_msg = json_escape(msg);
		esc_file = json_escape(fname);
		if (esc_msg != NULL && esc_file != NULL)
			compat_asprintf(&out,
					"{\"time\":\"%s\",\"level\":\"%s\",\"pid\":%llu,\"file\":\"%s\",\"line\":%d,\"msg\":\"%s\"}\n",
					timestamp, level_name(level), LOGGER_GET_PID(),
					esc_file, line, esc_msg);
	} else {
		compat_asprintf(&out, "[%s | %-9s | P.%-5llu | %-31s | %4d | %s\n",
				timestamp, level_name(level), LOGGER_GET_PID(),
				fname, line, msg);
	}
	compat_asprintf(&sys, "%s:%d %s", fname, line, msg);

	if (out != NULL && sys != NULL) {
		if (g.cfg.async && g.worker_running) {
			enqueue_locked(level, out, sys);
			out = sys = NULL;		/* now owned by the queue */
		} else {
			emit_record_locked(level, out, sys);
		}
	}
	free(out);
	free(sys);
	free(msg);
	free(esc_msg);
	free(esc_file);
}

/* Session records use the regular formatter. */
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
	if (ret == 0) {
		install_signal_handlers_locked();
		session_start_locked();
	}
	UNLOCK();
	return ret;
}

int logger_init_from_config(const char *config_file)
{
	logcfg_t next;
	time_t mtime;
	long long size;

	if (config_file == NULL)
		config_file = getenv(LOGGER_CONFIG_ENV);
	if (config_file == NULL)
		config_file = "logconfig.conf";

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
		fprintf(stderr, "logger: cannot open log file '%s': %s\n",
				g.cfg.file, strerror(errno));
		g.initialized = 0;
		UNLOCK();
		return -1;
	}
	if (g.cfg.to_syslog)
		open_syslog_locked();
	install_signal_handlers_locked();
	session_start_locked();
	if (g.cfg.async)
		start_worker_locked();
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

	/* Write everything still queued before the session end is recorded. */
	stop_worker();

	LOCK();
	if (g.initialized) {
		session_end_locked();
		if (g.cfg.to_file && g.fd >= 0)
			sync_result = sync_file_locked();
		close_file_locked();
		if (g.cfg.to_syslog)
			sink_syslog_close();
		g.initialized = 0;
		g.has_config = 0;
	}
	UNLOCK();
	return sync_result == 0 ? 0 : -1;
}

/* Handles a pending signal. Called from normal application code. */
int logger_process_pending_signal(void)
{
#ifdef _WIN32
	return 0;
#else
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
	UNLOCK();

	if (signum == SIGHUP) {
		LOCK();
		reload_locked(1);
		UNLOCK();
		return 0;
	}

	switch (signum) {
	case SIGINT:  name = "SIGINT";  break;
	case SIGTERM: name = "SIGTERM"; break;
	default: break;
	}

	/* Let the async writer finish, then record the termination reason. */
	stop_worker();

	LOCK();
	if (g.initialized) {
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
		if (g.cfg.to_syslog)
			sink_syslog_close();
		g.initialized = 0;
		g.has_config = 0;
	}
	UNLOCK();
	return 1;
#endif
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
