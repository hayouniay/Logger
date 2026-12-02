/*
 * Sample program: configures the logger from a file, then logs.
 *
 * Usage: LoggerSample [--once] [config-file]
 *   config-file defaults to $LOGGER_CONFIG, then logconfig.conf.
 *   --once  exit after logging (used by the tests). Without it the program
 *           keeps running until SIGINT/SIGTERM, so the configuration can be
 *           edited (or SIGHUP sent) while it runs.
 *
 * Edit the configuration file while the program runs: level, outputs, file
 * size and rotation take effect on subsequent messages, without rebuilding.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <logger.h>

#ifndef _WIN32
#include <time.h>
#endif

int main(int argc, char **argv)
{
	const char *config = NULL;
	int once = 0;
	int i;
	int running = 1;

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--once") == 0)
			once = 1;
		else
			config = argv[i];
	}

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

	for (i = 0; i < 10; i++)
		log_debug("%s", "debug message");

	log_info("Application is running. Press Ctrl+C to stop.");

	if (once) {
		log_error("this is an error");
		logger_close();
		return EXIT_SUCCESS;
	}

#ifndef _WIN32
	while (running) {
		/* The signal handler only records the signal. This call handles it
		** from normal context: a reload for SIGHUP, a clean shutdown otherwise. */
		if (logger_process_pending_signal()) {
			running = 0;
			break;
		}

		/* Replace this delay with the application's normal work. */
		struct timespec delay = { 0, 100000000L }; /* 100 ms */
		nanosleep(&delay, NULL);
	}
	/* logger_process_pending_signal() has already closed the logger. */
#else
	/* Windows: no signal processing here, so log and close normally. */
	log_error("this is an error");
	logger_close();
#endif
	return EXIT_SUCCESS;
}
