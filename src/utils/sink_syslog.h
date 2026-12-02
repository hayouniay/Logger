/*
 * sink_syslog.h
 *
 * Internal: syslog output (see sink_syslog.c).
 */

#ifndef SINK_SYSLOG_H_
#define SINK_SYSLOG_H_

void sink_syslog_open(const char *ident);
void sink_syslog_send(int level, const char *msg);
void sink_syslog_close(void);

#endif /* SINK_SYSLOG_H_ */
