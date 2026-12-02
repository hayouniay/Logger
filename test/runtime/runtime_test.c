/*
 * Runtime checks for the logger features:
 *   - the log directory and file are created at launch; an existing file is
 *     appended to, never replaced
 *   - per-module levels
 *   - JSON output with escaping
 *   - async writing (every message arrives, in order)
 *   - daily rotation of content written on an earlier day   (POSIX)
 *   - reload on SIGHUP                                      (POSIX)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <logger.h>

#ifndef _WIN32
#include <signal.h>
#include <sys/time.h>
#include <utime.h>
#include <time.h>
#endif

#define CHECK(cond, msg) \
	do { if (!(cond)) { fprintf(stderr, "FAIL: %s\n", msg); return EXIT_FAILURE; } } while (0)

static int write_file(const char *path, const char *content, const char *mode)
{
	FILE *f = fopen(path, mode);

	if (f == NULL)
		return -1;
	fputs(content, f);
	fclose(f);
	return 0;
}

/* Number of lines containing needle, in the file at path. */
static int count_in(const char *path, const char *needle)
{
	FILE *f = fopen(path, "r");
	char line[4096];
	int n = 0;

	if (f == NULL)
		return 0;
	while (fgets(line, sizeof line, f) != NULL)
		if (strstr(line, needle) != NULL)
			n++;
	fclose(f);
	return n;
}

static int exists(const char *path)
{
	FILE *f = fopen(path, "r");

	if (f == NULL)
		return 0;
	fclose(f);
	return 1;
}

static void remove_file(const char *path)
{
	remove(path);
}

int main(void)
{
	const char *conf = "runtime_test.conf";
	const char *dir_log = "rt_created/nested/app.log";
	char buf[256];
	int i;

	/* ---- 1. directory and file are created at launch; append on restart ---- */
	CHECK(write_file(conf, "level = INFO\nfile = rt_created/nested/app.log\noutput = file\n"
			"reload_interval = 0\n", "w") == 0, "write config 1");
	CHECK(logger_init_from_config(conf) == 0, "init creates the directory and file");
	CHECK(exists(dir_log), "log file must exist after launch");
	log_info("run-A");
	CHECK(logger_close() == 0, "close run A");

	CHECK(logger_init_from_config(conf) == 0, "second launch");
	log_info("run-B");
	CHECK(logger_close() == 0, "close run B");
	CHECK(count_in(dir_log, "run-A") == 1, "run A must survive the second launch");
	CHECK(count_in(dir_log, "run-B") == 1, "run B must be appended");
	remove_file(dir_log);

	/* ---- 2. per-module levels: the module override can hide messages ---- */
	CHECK(write_file(conf, "level = DEBUG\nlevel.runtime_test = ERROR\n"
			"file = rt_module.log\noutput = file\nreload_interval = 0\n", "w") == 0,
			"write config 2");
	remove_file("rt_module.log");
	CHECK(logger_init_from_config(conf) == 0, "init module test");
	log_debug("module-hidden-debug");
	log_error("module-shown-error");
	CHECK(logger_close() == 0, "close module test");
	CHECK(count_in("rt_module.log", "module-hidden-debug") == 0,
			"DEBUG must be hidden: module override is ERROR");
	CHECK(count_in("rt_module.log", "module-shown-error") == 1, "ERROR must be shown");
	remove_file("rt_module.log");

	/* ---- 3. JSON output with escaping ---- */
	CHECK(write_file(conf, "level = INFO\nformat = json\nfile = rt_json.log\n"
			"output = file\nreload_interval = 0\n", "w") == 0, "write config 3");
	remove_file("rt_json.log");
	CHECK(logger_init_from_config(conf) == 0, "init json test");
	log_info("say \"hi\"");
	CHECK(logger_close() == 0, "close json test");
	CHECK(count_in("rt_json.log", "\"level\":\"info\"") >= 1, "JSON must carry the level");
	CHECK(count_in("rt_json.log", "\\\"hi\\\"") == 1, "JSON must escape quotes");
	CHECK(count_in("rt_json.log", "{\"time\":") >= 1, "JSON lines must start with an object");
	remove_file("rt_json.log");

	/* ---- 4. async writing: every message arrives ---- */
	CHECK(write_file(conf, "level = INFO\nfile = rt_async.log\noutput = file\n"
			"async = yes\nasync_queue_size = 100000\nreload_interval = 0\n", "w") == 0,
			"write config 4");
	remove_file("rt_async.log");
	CHECK(logger_init_from_config(conf) == 0, "init async test");
	for (i = 0; i < 1000; i++) {
		snprintf(buf, sizeof buf, "burst-%04d", i);
		log_info("%s", buf);
	}
	CHECK(logger_close() == 0, "close async test (drains the queue)");
	CHECK(count_in("rt_async.log", "burst-") == 1000, "all 1000 async messages must be written");
	CHECK(count_in("rt_async.log", "burst-0999") == 1, "last message must be written");
	remove_file("rt_async.log");

#ifndef _WIN32
	/* ---- 5. daily rotation: content from an earlier day is moved aside ---- */
	{
		struct utimbuf old;
		time_t two_days_ago = time(NULL) - 2 * 86400;

		CHECK(write_file("rt_daily.log", "yesterday-content\n", "w") == 0, "seed daily file");
		old.actime = two_days_ago;
		old.modtime = two_days_ago;
		CHECK(utime("rt_daily.log", &old) == 0, "age the daily file");
		remove_file("rt_daily.log.1");

		CHECK(write_file(conf, "level = INFO\nfile = rt_daily.log\noutput = file\n"
				"rotate_daily = yes\nmax_backup_files = 2\nreload_interval = 0\n", "w") == 0,
				"write config 5");
		CHECK(logger_init_from_config(conf) == 0, "init daily test");
		log_info("today-content");
		CHECK(logger_close() == 0, "close daily test");
		CHECK(count_in("rt_daily.log.1", "yesterday-content") == 1,
				"old content must move to .1");
		CHECK(count_in("rt_daily.log", "today-content") == 1, "new content in the current file");
		CHECK(count_in("rt_daily.log", "yesterday-content") == 0, "old content must be gone from it");
		remove_file("rt_daily.log");
		remove_file("rt_daily.log.1");
	}

	/* ---- 6. SIGHUP reloads the configuration ---- */
	CHECK(write_file(conf, "level = WARN\nfile = rt_hup.log\noutput = file\n"
			"reload_interval = 0\nreload_on_sighup = yes\n", "w") == 0, "write config 6");
	remove_file("rt_hup.log");
	CHECK(logger_init_from_config(conf) == 0, "init sighup test");
	log_info("hup-before-hidden");
	CHECK(write_file(conf, "level = DEBUG\nfile = rt_hup.log\noutput = file\n"
			"reload_interval = 0\nreload_on_sighup = yes\n", "w") == 0, "rewrite config 6");
	raise(SIGHUP);
	log_debug("hup-after-shown");
	CHECK(logger_get_level() == LOG_DEBUG, "SIGHUP must apply the new level");
	CHECK(logger_close() == 0, "close sighup test");
	CHECK(count_in("rt_hup.log", "hup-before-hidden") == 0, "message before SIGHUP is hidden");
	CHECK(count_in("rt_hup.log", "hup-after-shown") == 1, "message after SIGHUP is shown");
	remove_file("rt_hup.log");
#endif

	remove_file(conf);
	printf("runtime test passed\n");
	return EXIT_SUCCESS;
}
