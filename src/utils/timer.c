/*
 * timer.c
 *
 *  Created on: Nov 5, 2022
 *      Author: hayouniaymen
 */

#include <timer.h>

char	*logger_get_time(void){
	time_t		tm;
	char		*buf;
	struct tm	*tm_info;

	if (!(buf = (char *)malloc(sizeof(char) * 9)))
		return (NULL);
	tm = time(NULL);
	tm_info = localtime(&tm);
	strftime(buf, 9, "%H:%M:%S", tm_info);
	return (buf);
}

