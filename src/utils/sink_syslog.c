/*
 * sink_syslog.c
 *
 * Syslog output. This file is kept apart from logger.c on purpose: <syslog.h>
 * defines LOG_INFO, LOG_DEBUG, ... with values that clash with the logger's
 * own level constants, so it must never be included together with logger.h.
 *
 * Levels are passed as plain numbers (LOG_FATAL = 1 ... LOG_TRACE = 6).
 */

#include "sink_syslog.h"

#ifndef _WIN32

#include <syslog.h>

void sink_syslog_open(const char *ident)
{
	/* openlog keeps the pointer: the caller must keep ident alive. */
	openlog(ident, LOG_PID, LOG_USER);
}

void sink_syslog_send(int level, const char *msg)
{
	int pri;

	switch (level) {
	case 1:  pri = LOG_CRIT;    break;	/* FATAL */
	case 2:  pri = LOG_ERR;     break;	/* ERROR */
	case 3:  pri = LOG_WARNING; break;	/* WARN  */
	case 4:  pri = LOG_INFO;    break;	/* INFO  */
	default: pri = LOG_DEBUG;   break;	/* DEBUG, TRACE */
	}
	syslog(pri, "%s", msg);
}

void sink_syslog_close(void)
{
	closelog();
}

#else /* Windows has no syslog: these calls do nothing. */

void sink_syslog_open(const char *ident) { (void)ident; }
void sink_syslog_send(int level, const char *msg) { (void)level; (void)msg; }
void sink_syslog_close(void) { }

#endif
