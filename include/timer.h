/*
 * timer.h
 *
 * Internal helpers shared by the logger sources.
 *
 *  Created on: Nov 5, 2022
 *      Author: hayouniaymen
 */

#ifndef INCLUDE_TIMER_H_
#define INCLUDE_TIMER_H_

/* Must come before any system header so glibc exposes asprintf/vasprintf/dprintf. */
#ifndef _GNU_SOURCE
# define _GNU_SOURCE
#endif

# include <stdarg.h>
# include <stdio.h>
# include <stdlib.h>
# include <time.h>
# include <string.h>

# include "compat.h"

/*
** Macro to get the basename of the __FILE__ macro.
*/

# define __FILENAME__	(strrchr(__FILE__, '/') ? strrchr(__FILE__, '/') + 1 : __FILE__)

/* Returns a malloc'ed "HH:MM:SS" string (caller frees it). */
char	*logger_get_time(void);

#endif /* INCLUDE_TIMER_H_ */
