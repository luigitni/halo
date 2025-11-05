#include "db_paths.h"
#include "config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static char g_db_dir_path[1024] = {0};

int paths_init(const char *base_path_override) {
	if (g_db_dir_path[0] != '\0') {
		return 0;
	}

	const char *base_dir = base_path_override;

	if (base_dir == NULL) {
		base_dir = getenv("HOME");

		if (base_dir == NULL) {
			fprintf(stderr,
			        "Error: HOME environment variable not set and no override "
			        "provided.\n");

			return -1;
		}
	}

	snprintf(
	    g_db_dir_path, sizeof(g_db_dir_path), "%s/%s", base_dir, DATA_DIR_NAME);

	struct stat st = {0};
	if (stat(g_db_dir_path, &st) == -1) {
		if (mkdir(g_db_dir_path, 0700) == -1) {
			perror("paths_init: mkdir data directory");

			return -1;
		}
	}

	return 0;
}

char *get_log_file_path(void) {
	if (g_db_dir_path[0] == '\0') {
		fprintf(
		    stderr,
		    "Error: paths_init() must be called before getting file paths.\n");

		return NULL;
	}

	static char path[1024];
	int required_len =
	    snprintf(path, 1024, "%s/%s", g_db_dir_path, LOG_FILE_NAME);

	if (required_len < 0 || (size_t)required_len >= sizeof(path)) {
		return NULL;
	}

	return path;
}

char *get_index_file_path(void) {
	if (g_db_dir_path[0] == '\0') {
		fprintf(
		    stderr,
		    "Error: paths_init() must be called before getting file paths.\n");

		return NULL;
	}

	static char path[1024];
	int required_len =
	    snprintf(path, 1024, "%s/%s", g_db_dir_path, SHARED_MEM_FILENAME);

	if (required_len < 0 || (size_t)required_len >= sizeof(path)) {
		return NULL;
	}

	return path;
}
