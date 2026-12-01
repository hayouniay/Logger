/*
 * logcfg.c
 *
 * Parses the logger configuration file. Format:
 *
 *     # comment (also ';' and lines starting with '[')
 *     key = value
 *
 * Keys are case-insensitive. Unknown keys are reported and ignored.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "logcfg.h"
#include <logger.h>

#define CFG_LINE_MAX 512

static int ieq(const char *a, const char *b)
{
	while (*a && *b) {
		if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
			return 0;
		a++;
		b++;
	}
	return *a == *b;
}

static char *trim(char *s)
{
	char *e;

	while (*s && isspace((unsigned char)*s))
		s++;
	e = s + strlen(s);
	while (e > s && isspace((unsigned char)e[-1]))
		*--e = '\0';
	return s;
}

static void cfg_warn(const char *path, int lineno, const char *msg, const char *arg)
{
	fprintf(stderr, "logger: %s:%d: %s%s\n", path, lineno, msg, arg ? arg : "");
}

/* Parses an unsigned integer with an optional K, M or G suffix (1024 based). */
static int parse_size(const char *v, long long *out)
{
	char *end;
	long long n;

	n = strtoll(v, &end, 10);
	if (end == v || n < 0)
		return -1;
	switch (toupper((unsigned char)*end)) {
	case 'K': n *= 1024LL; end++; break;
	case 'M': n *= 1024LL * 1024LL; end++; break;
	case 'G': n *= 1024LL * 1024LL * 1024LL; end++; break;
	default: break;
	}
	if (toupper((unsigned char)*end) == 'B')
		end++;
	while (isspace((unsigned char)*end))
		end++;
	if (*end != '\0')
		return -1;
	*out = n;
	return 0;
}

static int parse_int(const char *v, int *out)
{
	char *end;
	long n;

	n = strtol(v, &end, 10);
	while (isspace((unsigned char)*end))
		end++;
	if (end == v || *end != '\0' || n < 0 || n > 1000000)
		return -1;
	*out = (int)n;
	return 0;
}

static void apply(const char *key, const char *val, logcfg_t *c,
		const char *path, int lineno)
{
	int n;
	long long sz;

	if (ieq(key, "level")) {
		n = logcfg_level_from_name(val);
		if (n < 0)
			cfg_warn(path, lineno, "unknown level ", val);
		else
			c->level = n;
	} else if (ieq(key, "output")) {
		if (ieq(val, "file")) {
			c->to_file = 1; c->to_console = 0;
		} else if (ieq(val, "console")) {
			c->to_file = 0; c->to_console = 1;
		} else if (ieq(val, "both")) {
			c->to_file = 1; c->to_console = 1;
		} else {
			cfg_warn(path, lineno, "output must be file, console or both", NULL);
		}
	} else if (ieq(key, "file")) {
		snprintf(c->file, sizeof c->file, "%s", val);
	} else if (ieq(key, "console")) {
		if (ieq(val, "stdout"))
			c->console_stdout = 1;
		else if (ieq(val, "stderr"))
			c->console_stdout = 0;
		else
			cfg_warn(path, lineno, "console must be stdout or stderr", NULL);
	} else if (ieq(key, "max_file_size")) {
		if (parse_size(val, &sz) < 0)
			cfg_warn(path, lineno, "invalid size ", val);
		else
			c->max_file_size = sz;
	} else if (ieq(key, "max_backup_files")) {
		if (parse_int(val, &n) < 0)
			cfg_warn(path, lineno, "invalid count ", val);
		else
			c->max_backup_files = n;
	} else if (ieq(key, "reload_interval")) {
		if (parse_int(val, &n) < 0)
			cfg_warn(path, lineno, "invalid interval ", val);
		else
			c->reload_interval = n;
	} else {
		cfg_warn(path, lineno, "unknown key ", key);
	}
}

void logcfg_defaults(logcfg_t *c)
{
	memset(c, 0, sizeof *c);
	c->level = LOG_INFO;
	c->to_file = 1;
	c->to_console = 0;
	c->console_stdout = 0;
	snprintf(c->file, sizeof c->file, "%s", LOG_FILE_PATH);
	c->max_file_size = 0;
	c->max_backup_files = 5;
	c->reload_interval = 2;
}

int logcfg_level_from_name(const char *name)
{
	static const char *const names[] = {
		"OFF", "FATAL", "ERROR", "WARN", "INFO", "DEBUG", "TRACE"
	};
	int i;

	if (name[0] >= '0' && name[0] <= '6' && name[1] == '\0')
		return name[0] - '0';
	for (i = 0; i <= LOG_TRACE; i++)
		if (ieq(name, names[i]))
			return i;
	if (ieq(name, "WARNING"))
		return LOG_WARN;
	return -1;
}

int logcfg_load(const char *path, logcfg_t *c)
{
	FILE *fp;
	char buf[CFG_LINE_MAX];
	char *s, *eq;
	int lineno = 0;

	fp = fopen(path, "r");
	if (fp == NULL)
		return -1;
	while (fgets(buf, sizeof buf, fp) != NULL) {
		lineno++;
		s = trim(buf);
		if (*s == '\0' || *s == '#' || *s == ';' || *s == '[')
			continue;
		eq = strchr(s, '=');
		if (eq == NULL) {
			cfg_warn(path, lineno, "expected 'key = value'", NULL);
			continue;
		}
		*eq = '\0';
		apply(trim(s), trim(eq + 1), c, path, lineno);
	}
	fclose(fp);
	return 0;
}
