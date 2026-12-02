
/*
 * Sample program: configures the logger from a file, then logs.
 *
 * Usage: LoggerSample [config-file]
 * Default: logconfig.conf
 *
 * Edit the configuration file while the program runs: updated settings
 * take effect on subsequent log messages.
 *
 * Press Ctrl+C to request a graceful shutdown on POSIX systems.
 */

#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <logger.h>

#ifndef _WIN32
#include <time.h>
#endif

int main(int argc, char **argv)
{
	const char *config = (argc > 1) ? argv[1] : "logconfig.conf";
	int running = 1;

	puts("!!!Hello World!!!");

	if (logger_init_from_config(config) != 0) {
		fprintf(stderr, "No usable config, using built-in defaults\n");
		if (logger_init(LOG_TRACE, LOG_FILE_PATH) != 0) {
			fprintf(stderr, "Failed to open the logger\n");
			return EXIT_FAILURE;
		}
	}

	log_info("application started (level %d)", logger_get_level());
	log_warn("this is a warning");

	for (int i = 0; i < 10; i++) {
		log("%s", "debug message");
	}

	log_info("Application is running. Press Ctrl+C to stop.");

#ifndef _WIN32
	while (running) 
	{
		/*
		 * The signal handler only records the signal.
		 * This function performs logging and file operations safely
		 * from normal application context.
		 */
		if (logger_process_pending_signal()) 
		{
			running = 0;
			break;
		}

		/*
		 * Replace this delay with your application's normal work.
		 * Keep checking logger_process_pending_signal() regularly.
		 */
		struct timespec delay = { 0, 100000000L }; /* 100 ms */
		nanosleep(&delay, NULL);
	}

	/*
	 * The signal-processing function closes the logger after handling
	 * the signal, so do not call logger_close() a second time.
	*/
#else
	/*
	 * Windows version: no POSIX logger_process_pending_signal().
	 * This sample logs and closes normally.
	 */
	logger_close();
#endif

	return EXIT_SUCCESS;
}
