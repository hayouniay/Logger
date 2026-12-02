/*
 * compat.h
 *
 * Thin portability layer. Linux/macOS (glibc/BSD libc) provide asprintf,
 * vasprintf, dprintf, open, write and close. MSVC and MinGW do not provide all
 * of them, so minimal equivalents are supplied here for Windows builds.
 */

#ifndef COMPAT_H_
#define COMPAT_H_

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#ifdef _WIN32

#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>

static int compat_vasprintf(char **out, const char *fmt, va_list ap)
{
	va_list cp;
	int n;
	char *buf;

	va_copy(cp, ap);
	n = vsnprintf(NULL, 0, fmt, cp);
	va_end(cp);
	if (n < 0)
		return -1;
	buf = (char *)malloc((size_t)n + 1);
	if (buf == NULL)
		return -1;
	vsnprintf(buf, (size_t)n + 1, fmt, ap);
	*out = buf;
	return n;
}

static int compat_asprintf(char **out, const char *fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = compat_vasprintf(out, fmt, ap);
	va_end(ap);
	return n;
}

static int compat_dprintf(int fd, const char *fmt, ...)
{
	va_list ap;
	char *s;
	int n;

	va_start(ap, fmt);
	n = compat_vasprintf(&s, fmt, ap);
	va_end(ap);
	if (n < 0)
		return -1;
	_write(fd, s, (unsigned int)n);
	free(s);
	return n;
}

static int compat_write(int fd, const void *buf, size_t n)
{
	return _write(fd, buf, (unsigned int)n);
}

#define compat_open(path, flags, mode) _open((path), (flags), (mode))
#define compat_close(fd) _close(fd)

#else /* POSIX */

#include <fcntl.h>
#include <unistd.h>

#define compat_vasprintf vasprintf
#define compat_asprintf asprintf
#define compat_dprintf dprintf
#define compat_write(fd, buf, n) write((fd), (buf), (n))
#define compat_open open
#define compat_close close

#endif /* _WIN32 */

#endif /* COMPAT_H_ */
