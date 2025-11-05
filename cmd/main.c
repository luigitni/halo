#include "api.h"
#include "config.h"
#include "db_paths.h"
#include "shared_index.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CMD_SET_STR "set"
#define CMD_GET_STR "get"
#define CMD_DEL_STR "del"
#define CMD_TS_STR "ts"

typedef enum { CMD_SET, CMD_GET, CMD_DEL, CMD_TS, CMD_UNKNOWN } CommandType;

static void print_usage(const char *bin_name) {
	fprintf(stderr, "Usage:\n");
	fprintf(stderr, "  %s %s <key> <value>\n", bin_name, CMD_SET_STR);
	fprintf(stderr, "  %s %s <key>\n", bin_name, CMD_GET_STR);
	fprintf(stderr, "  %s %s <key>\n", bin_name, CMD_DEL_STR);
	fprintf(stderr, "  %s %s <key>\n", bin_name, CMD_TS_STR);
}

static void format_timestamp(uint64_t ms, char *buf, size_t len) {
	time_t seconds = ms / 1000;
	int milliseconds = ms % 1000;
	struct tm tm_info;

	localtime_r(&seconds, &tm_info);
	strftime(buf, len, "%Y-%m-%d %H:%M:%S", &tm_info);
	sprintf(buf + strlen(buf), ".%03d", milliseconds);
}

static CommandType parse_command(const char *cmd) {
	if (strcmp(cmd, CMD_SET_STR) == 0)
		return CMD_SET;
	if (strcmp(cmd, CMD_GET_STR) == 0)
		return CMD_GET;
	if (strcmp(cmd, CMD_DEL_STR) == 0)
		return CMD_DEL;
	if (strcmp(cmd, CMD_TS_STR) == 0)
		return CMD_TS;
	return CMD_UNKNOWN;
}

int main(int argc, char *argv[]) {
	if (argc < 3) {
		print_usage(argv[0]);
		return 1;
	}

	if (paths_init(NULL) != 0) {
		fprintf(stderr, "Error: Could not initialize database paths.\n");
		return 1;
	}

	int fd = -1;
	void *mem = index_open(&fd);
	if (mem == NULL) {
		fprintf(stderr, "Error: Could not open database index.\n");
		return 1;
	}

	const char *key = argv[2];
	CommandType command = parse_command(argv[1]);
	int exit_code = 0;

	switch (command) {
	case CMD_SET:
		if (argc != 4) {
			fprintf(
			    stderr, "Error: '%s' command requires a value.\n", CMD_SET_STR);
			print_usage(argv[0]);

			exit_code = 1;
		} else {
			const char *value = argv[3];
			if (halo_set(mem, key, value) != 0) {
				exit_code = 1;
			}
		}

		break;
	case CMD_GET: {
		char *value_out = NULL;
		if (halo_get(mem, key, &value_out) == 0) {
			printf("%s\n", value_out);
			free(value_out);
		} else {
			exit_code = 1;
		}

		break;
	}
	case CMD_DEL:
		if (halo_delete(mem, key) != 0) {
			exit_code = 1;
		}

		break;
	case CMD_TS: {
		uint64_t create_ts, update_ts;
		if (halo_ts(mem, key, &create_ts, &update_ts) == 0) {
			char created_buf[64];
			char updated_buf[64];
			format_timestamp(create_ts, created_buf, sizeof(created_buf));
			format_timestamp(update_ts, updated_buf, sizeof(updated_buf));
			printf("Created: %s\n", created_buf);
			printf("Updated: %s\n", updated_buf);
		} else {
			exit_code = 1;
		}

		break;
	}
	case CMD_UNKNOWN:
		fprintf(stderr, "Error: unknown command '%s'.\n", argv[1]);
		print_usage(argv[0]);
		exit_code = 1;

		break;
	}

	index_close(fd, mem);

	return exit_code;
}
