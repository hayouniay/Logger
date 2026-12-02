/*
 * logcfg.c
 *
 * Parses the logger configuration file. Format:
 *
 *     # comment (also ';' and lines starting with '[')
 *     key = value
 *
 * Keys are case-insensitive. Module names in "level.<module>" keep their case.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <logger.h>
#include "logcfg.h"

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

static int iprefix(const char *s, const char *prefix)
{
	while (*prefix) {
		if (tolower((unsigned char)*s) != tolower((unsigned char)*prefix))
			return 0;
		s++;
		prefix++;
	}
	return 1;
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

/* Unsigned integer with an optional K, M or G suffix (1024 based). */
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

static int parse_int(const char *v, int *out, long max)
{
	char *end;
	long n;

	n = strtol(v, &end, 10);
	while (isspace((unsigned char)*end))
		end++;
	if (end == v || *end != '\0' || n < 0 || n > max)
		return -1;
	*out = (int)n;
	return 0;
}

/* yes/no, true/false, on/off, 1/0. Returns -1 if not a boolean. */
static int parse_bool(const char *v)
{
	if (ieq(v, "yes") || ieq(v, "true") || ieq(v, "on") || ieq(v, "1"))
		return 1;
	if (ieq(v, "no") || ieq(v, "false") || ieq(v, "off") || ieq(v, "0"))
		return 0;
	return -1;
}

/* Comma-separated list of: file, console, syslog, both, none. */
static int parse_outputs(const char *v, logcfg_t *c)
{
	char buf[LOGGER_PATH_MAX];
	char *tok;
	int file = 0, console = 0, syslog = 0;

	snprintf(buf, sizeof buf, "%s", v);
	for (tok = strtok(buf, ","); tok != NULL; tok = strtok(NULL, ",")) {
		char *t = trim(tok);

		if (ieq(t, "file"))
			file = 1;
		else if (ieq(t, "console"))
			console = 1;
		else if (ieq(t, "syslog"))
			syslog = 1;
		else if (ieq(t, "both"))
			file = console = 1;
		else if (ieq(t, "none"))
			;
		else
			return -1;
	}
	c->to_file = file;
	c->to_console = console;
	c->to_syslog = syslog;
	return 0;
}

static void set_module_level(logcfg_t *c, const char *name, int level,
		const char *path, int lineno)
{
	int i;

	for (i = 0; i < c->nmod; i++) {
		if (strcmp(c->mod[i].name, name) == 0) {
			c->mod[i].level = level;
			return;
		}
	}
	if (c->nmod >= LOGGER_MAX_MODULES) {
		cfg_warn(path, lineno, "too many module levels, ignored ", name);
		return;
	}
	snprintf(c->mod[c->nmod].name, sizeof c->mod[c->nmod].name, "%s", name);
	c->mod[c->nmod].level = level;
	c->nmod++;
}

static void apply(const char *key, const char *val, logcfg_t *c,
		const char *path, int lineno)
{
	int n;
	long long sz;

	if (iprefix(key, "level.")) {
		char *name = trim((char *)key + 6);

		n = logcfg_level_from_name(val);
		if (*name == '\0')
			cfg_warn(path, lineno, "missing module name in ", key);
		else if (n < 0)
			cfg_warn(path, lineno, "unknown level ", val);
		else
			set_module_level(c, name, n, path, lineno);
	} else if (ieq(key, "level")) {
		n = logcfg_level_from_name(val);
		if (n < 0)
			cfg_warn(path, lineno, "unknown level ", val);
		else
			c->level = n;
	} else if (ieq(key, "output")) {
		if (parse_outputs(val, c) < 0)
			cfg_warn(path, lineno, "output must be a list of file, console, syslog, both, none", NULL);
	} else if (ieq(key, "format")) {
		if (ieq(val, "text"))
			c->json = 0;
		else if (ieq(val, "json"))
			c->json = 1;
		else
			cfg_warn(path, lineno, "format must be text or json", NULL);
	} else if (ieq(key, "file")) {
		snprintf(c->file, sizeof c->file, "%s", val);
	} else if (ieq(key, "console")) {
		if (ieq(val, "stdout"))
			c->console_stdout = 1;
		else if (ieq(val, "stderr"))
			c->console_stdout = 0;
		else
			cfg_warn(path, lineno, "console must be stdout or stderr", NULL);
	} else if (ieq(key, "syslog_ident")) {
		snprintf(c->syslog_ident, sizeof c->syslog_ident, "%s", val);
	} else if (ieq(key, "max_file_size")) {
		if (parse_size(val, &sz) < 0)
			cfg_warn(path, lineno, "invalid size ", val);
		else
			c->max_file_size = sz;
	} else if (ieq(key, "max_backup_files")) {
		if (parse_int(val, &n, 1000) < 0)
			cfg_warn(path, lineno, "invalid count ", val);
		else
			c->max_backup_files = n;
	} else if (ieq(key, "rotate_daily")) {
		if ((n = parse_bool(val)) < 0)
			cfg_warn(path, lineno, "rotate_daily must be yes or no", NULL);
		else
			c->rotate_daily = n;
	} else if (ieq(key, "reload_interval")) {
		if (parse_int(val, &n, 86400) < 0)
			cfg_warn(path, lineno, "invalid interval ", val);
		else
			c->reload_interval = n;
	} else if (ieq(key, "reload_on_sighup")) {
		if ((n = parse_bool(val)) < 0)
			cfg_warn(path, lineno, "reload_on_sighup must be yes or no", NULL);
		else
			c->reload_on_sighup = n;
	} else if (ieq(key, "async")) {
		if ((n = parse_bool(val)) < 0)
			cfg_warn(path, lineno, "async must be yes or no", NULL);
		else
			c->async = n;
	} else if (ieq(key, "async_queue_size")) {
		if (parse_int(val, &n, 1000000) < 0 || n == 0)
			cfg_warn(path, lineno, "invalid queue size ", val);
		else
			c->async_queue_size = n;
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
	c->to_syslog = 0;
	c->console_stdout = 0;
	c->json = 0;
	snprintf(c->file, sizeof c->file, "%s", LOG_FILE_PATH);
	snprintf(c->syslog_ident, sizeof c->syslog_ident, "%s", "logger");
	c->max_file_size = 0;
	c->max_backup_files = 5;
	c->rotate_daily = 0;
	c->reload_interval = 2;
	c->reload_on_sighup = 0;
	c->async = 0;
	c->async_queue_size = 4096;
	c->nmod = 0;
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
