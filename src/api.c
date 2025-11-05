#include "api.h"
#include "db_paths.h"
#include "log.h"
#include "shared_index.h"

#include <stdio.h>
#include <stdlib.h>
#include <sys/time.h>

static uint64_t get_timestamp_ms() {
	struct timeval tv;
	gettimeofday(&tv, NULL);
	return (uint64_t)tv.tv_sec * 1000 + (uint64_t)tv.tv_usec / 1000;
}

int halo_set(void *mem, const char *key, const char *value) {
	uint64_t now = get_timestamp_ms();

	uint32_t file_offset;
	uint16_t record_size;
	if (log_append(key, value, now, now, &file_offset, &record_size) !=
	    LOG_SUCCESS) {
		fprintf(stderr, "Error: Failed to write to database log.\n");

		return -1;
	}

	IndexRecordData new_record = {
	    .create_ts = now,
	    .update_ts = now,
	    .file_offset = file_offset,
	    .record_size = record_size,
	};

	if (index_upsert(mem, key, &new_record) != 0) {
		fprintf(stderr, "Error: Failed to update index.\n");

		// A record has been written to the log that is not indexed.
		// This will be cleaned up on the next rebuild.
		return -1;
	}

	return 0;
}

int halo_get(void *mem, const char *key, char **value_out) {
	IndexRecordData record;
	if (index_find(mem, key, &record) != 0) {
		fprintf(stderr, "Error: Key not found.\n");

		return -1;
	}

	char *log_path = get_log_file_path();
	if (!log_path) {
		return -1;
	}

	FILE *fp = fopen(log_path, "rb");
	if (!fp) {
		fprintf(stderr, "Error: Could not open database log file.\n");

		return -1;
	}

	size_t value_len;
	if (log_read_value_at_offset(fp,
	                             record.file_offset,
	                             record.record_size,
	                             value_out,
	                             &value_len) != LOG_SUCCESS) {
		fprintf(stderr, "Error: Failed to read value from log.\n");
		fclose(fp);

		return -1;
	}

	fclose(fp);

	return 0;
}

int halo_delete(void *mem, const char *key) {
	uint32_t offset;
	uint16_t size;

	// A delete is an append with a NULL value and a 0 create_ts.
	if (log_append(key, NULL, 0, get_timestamp_ms(), &offset, &size) !=
	    LOG_SUCCESS) {
		fprintf(stderr, "Error: Failed to write delete record to log.\n");

		return -1;
	}

	if (index_delete(mem, key) != 0) {
		fprintf(stderr, "Error: Failed to delete key from index.\n");

		return -1;
	}

	return 0;
}

int halo_ts(void *mem,
            const char *key,
            uint64_t *create_ts_out,
            uint64_t *update_ts_out) {
	IndexRecordData record;
	if (index_find(mem, key, &record) != 0) {
		fprintf(stderr, "Error: Key not found.\n");

		return -1;
	}

	*create_ts_out = record.create_ts;
	*update_ts_out = record.update_ts;

	return 0;
}
