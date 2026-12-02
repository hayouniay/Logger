/*
 * Checks that the logger reconfigures itself at runtime from its file:
 * level changes, explicit reload, and size-based rotation.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <logger.h>

#define CONF "reload_test.conf"
#define LOG  "reload_test.log"

#define CHECK(cond, msg) \
	do { if (!(cond)) { fprintf(stderr, "FAIL: %s\n", msg); return EXIT_FAILURE; } } while (0)

static int write_conf(const char *level, const char *extra)
{
	FILE *f = fopen(CONF, "w");

	if (f == NULL)
		return -1;
	fprintf(f, "level = %s\nfile = %s\noutput = file\nreload_interval = 0\n%s",
			level, LOG, extra);
	fclose(f);
	return 0;
}

static int count_in(const char *path, const char *needle)
{
	FILE *f = fopen(path, "r");
	char line[1024];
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

int main(void)
{
	char b1[64], b2[64];
	int i;

	remove(LOG);
	snprintf(b1, sizeof b1, "%s.1", LOG);
	snprintf(b2, sizeof b2, "%s.2", LOG);
	remove(b1);
	remove(b2);

	/* Phase 1: level WARN hides INFO but not ERROR. */
	CHECK(write_conf("WARN", "") == 0, "write config");
	CHECK(logger_init_from_config(CONF) == 0, "init from config");
	log_info("before-info");
	log_error("before-error");
	CHECK(count_in(LOG, "before-info") == 0, "INFO must be hidden at level WARN");
	CHECK(count_in(LOG, "before-error") == 1, "ERROR must be shown at level WARN");

	/* Phase 2: edit the file, reload, INFO now shows, no restart. */
	CHECK(write_conf("DEBUG", "") == 0, "rewrite config");
	CHECK(logger_reload() == 0, "explicit reload");
	CHECK(logger_get_level() == LOG_DEBUG, "new level applied after reload");
	log_info("after-info");
	CHECK(count_in(LOG, "after-info") == 1, "INFO must be shown after level change");

	/* Phase 3: enable rotation at 300 bytes, keep 2 backups. */
	CHECK(write_conf("DEBUG", "max_file_size = 300\nmax_backup_files = 2\n") == 0,
			"rewrite config with rotation");
	CHECK(logger_reload() == 0, "reload with rotation");
	for (i = 0; i < 40; i++)
		log_debug("rotation line %d", i);
	CHECK(logger_close() == 0, "close");

	CHECK(exists(b1), "rotated file .1 must exist");
	CHECK(exists(b2), "rotated file .2 must exist");
	/* The session footer written by logger_close() can rotate the last message
	** into a backup, so look for it in every retained file. */
	CHECK(count_in(LOG, "rotation line 39") + count_in(b1, "rotation line 39") +
			count_in(b2, "rotation line 39") == 1, "last line must be retained");
	CHECK(count_in(LOG, "rotation line 0") + count_in(b1, "rotation line 0") +
			count_in(b2, "rotation line 0") == 0, "oldest lines must be dropped");

	remove(CONF);
	printf("reload test passed\n");
	return EXIT_SUCCESS;
}
