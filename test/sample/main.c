/*
 * Sample program: configures the logger from a file, then logs.
 *
 * Usage: LoggerSample [config-file]   (default: logconfig.conf)
 *
 * Edit the configuration file while the program runs: the new level, output,
 * file size and rotation take effect on the next message, without rebuilding.
 */

#include <stdio.h>
#include <stdlib.h>
#include <logger.h>

int main(int argc, char **argv) {
	const char *config = (argc > 1) ? argv[1] : "logconfig.conf";

	puts("!!!Hello World!!!");

	if (logger_init_from_config(config) != 0) {
		fprintf(stderr, "no usable config, using built-in defaults\n");
		if (logger_init(LOG_TRACE, LOG_FILE_PATH) != 0) {
			fprintf(stderr, "failed to open the logger\n");
			return EXIT_FAILURE;
		}
	}

	log_info("application started (level %d)", logger_get_level());
	log_warn("this is a warning");

	for (int i = 0; i < 10; i++)
		log("%s", "debug message");

	log_error("this is an error");

	logger_close();
	return EXIT_SUCCESS;
}
