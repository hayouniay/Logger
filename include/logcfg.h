/*
 * logcfg.h
 *
 * Internal: parsing of the logger configuration file (key = value lines).
 */

#ifndef LOGCFG_H_
#define LOGCFG_H_

#define LOGGER_PATH_MAX 512

typedef struct logcfg {
	int			level;			/* LOG_* */
	int			to_file;		/* 1 = write to the log file */
	int			to_console;		/* 1 = write to the console */
	int			console_stdout;	/* 1 = stdout, 0 = stderr */
	char		file[LOGGER_PATH_MAX];
	long long	max_file_size;	/* bytes, 0 = never rotate */
	int			max_backup_files;
	int			reload_interval;	/* seconds, 0 = no automatic check */
} logcfg_t;

/* Fills c with the default settings. */
void	logcfg_defaults(logcfg_t *c);

/* Applies the settings found in path on top of c. Unknown or invalid lines
** produce a warning on stderr and are skipped.
** Returns 0 on success, -1 if the file cannot be opened. */
int		logcfg_load(const char *path, logcfg_t *c);

/* Level from its name (OFF, FATAL, ERROR, WARN, INFO, DEBUG, TRACE) or its
** number. Returns -1 if unknown. */
int		logcfg_level_from_name(const char *name);

#endif /* LOGCFG_H_ */
