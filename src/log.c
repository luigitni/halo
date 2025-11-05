#include "log.h"
#include "db_paths.h"
#include "murmurhash.h"

#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <unistd.h>

// we use a 16KB buffer here to demonstrate it is possible to read records that
// span multiple chunks.
// This reinforces our choice of addressing the records using 16bits is just
// a configuration and does not pose limits on the implementation.
#define REPLAY_BUFFER_SIZE (16 * 1024)
#define LARGE_RECORD_THRESHOLD (1 * 1024 * 1024)

static inline uint32_t compute_crc(const char *data, size_t data_len) {
	return murmurhash(data, (uint32_t)data_len, 0);
}

static int process_replay_record(const char *record_buffer,
                                 uint16_t record_size,
                                 uint32_t offset,
                                 log_replay_callback_t callback,
                                 void *user_data) {

	RecordHeader *header = (RecordHeader *)record_buffer;
	uint32_t stored_crc = header->record_crc;
	header->record_crc = 0;

	uint32_t computed_crc = compute_crc(record_buffer, record_size);
	header->record_crc = stored_crc;

	if (stored_crc != computed_crc) {
		fprintf(stderr,
		        "CRC mismatch during replay at offset %u. Skipping record.\n",
		        offset);

		return 0;
	}

	LogReplayRecord record = {
	    .key = record_buffer + sizeof(RecordHeader),
	    .header = *header,
	    .offset = offset,
	    .record_size = record_size,
	};

	return callback(user_data, &record);
}

LogResult log_append(const char *key,
                     const char *value,
                     uint64_t create_ts,
                     uint64_t update_ts,
                     uint32_t *file_offset_out,
                     uint16_t *record_size_out) {
	char *log_path = get_log_file_path();
	if (log_path == NULL) {

		return LOG_ERROR_IO;
	}

	FILE *fp = fopen(log_path, "ab");
	if (fp == NULL) {
		perror("log_append: open");

		return LOG_ERROR_IO;
	}

	int fd = fileno(fp);
	if (fd == 1) {
		perror("log_append: fileno");
		fclose(fp);

		return LOG_ERROR_IO;
	}

	if (flock(fd, LOCK_EX) != 0) {
		perror("log_append: flock");
		fclose(fp);

		return LOG_ERROR_IO;
	}

	long current_offset = ftell(fp);
	if (current_offset == -1) {
		perror("log_append: ftell");
		fclose(fp);
		flock(fd, LOCK_UN);

		return LOG_ERROR_IO;
	}
	*file_offset_out = (uint32_t)current_offset;

	size_t key_len = strlen(key);
	size_t value_len = (value != NULL) ? strlen(value) : 0;

	RecordHeader header = {
	    .create_ts = create_ts,
	    .update_ts = update_ts,
	    .record_crc = 0,
	    .flags = (value != NULL) ? FLAG_NONE : FLAG_DELETED,
	    .key_size = key_len,
	    .value_size = value_len,
	};

	RecordFooter footer;
	size_t total_record_size =
	    sizeof(header) + key_len + value_len + sizeof(footer);

	if (total_record_size > UINT16_MAX) {
		fprintf(stderr,
		        "Error: record size exceeds maximum size of %u bytes.\n",
		        UINT16_MAX);
		fclose(fp);
		flock(fd, LOCK_UN);

		return LOG_ERROR_TOO_LARGE;
	}
	footer.total_size = (uint16_t)total_record_size;
	*record_size_out = footer.total_size;

	char *record_buffer = malloc(total_record_size);
	if (record_buffer == NULL) {
		perror("log_append: malloc for record buffer");
		fclose(fp);
		flock(fd, LOCK_UN);

		return LOG_ERROR_IO;
	}

	char *p = record_buffer;
	memcpy(p, &header, sizeof(header));
	p += sizeof(header);
	memcpy(p, key, key_len);
	p += key_len;
	if (value_len > 0) {
		memcpy(p, value, value_len);
		p += value_len;
	}

	memcpy(p, &footer, sizeof(footer));

	header.record_crc = compute_crc(record_buffer, total_record_size);

	memcpy(record_buffer, &header, sizeof(header));

	if (fwrite(record_buffer, total_record_size, 1, fp) != 1) {
		perror("log_append: fwrite record_buffer");
		free(record_buffer);
		fclose(fp);
		flock(fd, LOCK_UN);

		return LOG_ERROR_IO;
	}

	free(record_buffer);

	// default to fsync and flush to disk
	// This has a write performance penalty but
	// ensures (almost) that writes are persisted right away.
	// It's an arbitrary choice that prioritises durability
	// at the cost of lower write throughput.
	// This could be configurable, but for simplicity we
	// stick to this strategy for the scope of the project.
	if (fsync(fd) != 0) {
		perror("log_append: fsync");
		fclose(fp);
		flock(fd, LOCK_UN);

		return LOG_ERROR_IO;
	}

	flock(fd, LOCK_UN);

	if (fclose(fp) != 0) {
		perror("log_append: fclose");

		return LOG_ERROR_IO;
	}

	return LOG_SUCCESS;
}

LogResult log_read_value_at_offset(FILE *fp,
                                   uint32_t offset,
                                   uint16_t record_size,
                                   char **value_out,
                                   size_t *value_len_out) {

	if (fseek(fp, offset, SEEK_SET) != 0) {
		perror("log_read_value_at_offset: fseek");

		return LOG_ERROR_IO;
	}

	char *record_buf = malloc(record_size);
	if (record_buf == NULL) {
		perror("log_read_value_at_offset: could not allocate to read record");

		return LOG_ERROR_IO;
	}

	if (fread(record_buf, record_size, 1, fp) != 1) {
		if (!feof(fp))
			perror("log_read_value_at_offset: fread header");

		free(record_buf);

		return LOG_ERROR_IO;
	}

	RecordHeader *header = (RecordHeader *)record_buf;
	uint32_t stored_crc = header->record_crc;
	header->record_crc = 0;

	uint32_t crc = compute_crc(record_buf, (size_t)record_size);

	if (stored_crc != crc) {
		fprintf(stderr,
		        "Error: CRC mismatch for record at offset %u. Data corruption "
		        "detected.\n",
		        offset);

		free(record_buf);

		return LOG_ERROR_CORRUPTION;
	}

	*value_len_out = header->value_size;
	*value_out = malloc(header->value_size + 1);
	if (*value_out == NULL) {
		perror("log_read_value_at_offset: could not allocate value");
		free(record_buf);

		return LOG_ERROR_IO;
	}

	char *value_ptr = record_buf + sizeof(RecordHeader) + header->key_size;
	memcpy(*value_out, value_ptr, header->value_size);
	(*value_out)[header->value_size] = '\0';

	free(record_buf);

	return LOG_SUCCESS;
}

/**
 * Iterates backwards over the log file to replay its contents.
 *
 * This function is the core of the index rebuilding process. It reads the log
 * file from end to start in efficient chunks to minimize disk seeks. For each
 * valid record it finds, it invokes a user-provided callback function.
 *
 * - Records that span across the boundary of two read chunks prompt a new
 * buffered read starting from their footer position.
 * - Records that are larger than the internal replay buffer, are handled
 * by a direct, targeted read to avoid out-of-memory errors. To simplify our
 * model, The CRC for these very large records is skipped as a trade-off. (We
 * could break down large records into 4kb pages and CRC each of them, but this
 * increases complexity and we keep it out of scope for the moment.)
 *
 * @param callback A function pointer that will be called for each valid record.
 * @param user_data A void pointer to user-defined state that will be passed
 * to the callback, allowing it to maintain state across calls.
 *
 * @return 0 on success. Returns a non-zero value on I/O error or if the
 * callback requests an early stop.
 */
LogResult log_replay(log_replay_callback_t callback, void *user_data) {
	char *log_path = get_log_file_path();
	if (log_path == NULL) {
		perror("log_replay: get_log_file_path");

		return LOG_ERROR_IO;
	}

	FILE *fp = fopen(log_path, "rb");
	if (fp == NULL) {
		if (errno == ENOENT)
			return 0;
		perror("log_replay: fopen");

		return LOG_ERROR_IO;
	}

	if (fseek(fp, 0, SEEK_END) != 0) {
		perror("log_replay: fseek");
		fclose(fp);

		return LOG_ERROR_IO;
	}

	long file_size = ftell(fp);
	if (file_size == -1) {
		perror("log_replay: ftell");
		fclose(fp);

		return LOG_ERROR_IO;
	}

	char replay_buffer[REPLAY_BUFFER_SIZE];
	long current_file_pos = file_size;
	LogResult result = 0;

	while (current_file_pos > 0) {
		// If the file is smaller than REPLAY_BUFFER_SIZE, read the whole
		// buffer.
		long read_size = (current_file_pos > REPLAY_BUFFER_SIZE)
		                     ? REPLAY_BUFFER_SIZE
		                     : current_file_pos;
		long chunk_start_pos = current_file_pos - read_size;

		// seek to the start of the chunk
		if (fseek(fp, chunk_start_pos, SEEK_SET) != 0) {
			perror("log_replay: fseek to chunk");
			result = LOG_ERROR_IO;

			break;
		}

		if (fread(replay_buffer, read_size, 1, fp) != 1) {
			fprintf(
			    stderr, "Could not read chunk at pos %ld\n", chunk_start_pos);
			result = LOG_ERROR_IO;

			break;
		}

		// position our "pointer" at the end of the chunk
		unsigned long buffer_pos = read_size;
		while (buffer_pos > 0) {
			if (buffer_pos < sizeof(RecordFooter)) {
				// not enough space for a full footer
				// we are almost at the start of the chunk.
				buffer_pos = 0;

				continue;
			}

			RecordFooter footer;
			memcpy(&footer,
			       (replay_buffer + buffer_pos) - sizeof(RecordFooter),
			       sizeof(RecordFooter));

			if (footer.total_size == 0) {
				fprintf(stderr,
				        "Invalid record size 0 in footer. Data is likely "
				        "corrupted.\n");

				result = LOG_ERROR_IO;

				break;
			}

			long record_file_offset =
			    (chunk_start_pos + buffer_pos) - footer.total_size;

			// if the record is larger than the REPLAY_BUFFER_SIZE, we don't
			// read the chunk in memory, we just fseek to the end.
			// We skip the CRC checks here to avoid exploding complexity
			if (footer.total_size > REPLAY_BUFFER_SIZE) {
				if (fseek(fp, record_file_offset, SEEK_SET) != 0) {
					result = LOG_ERROR_IO;

					break;
				}

				struct {
					RecordHeader header;
					char key_buffer[MAX_KEY_SIZE];
				} record_start;

				if (fread(&record_start, sizeof(record_start), 1, fp) != 1) {
					if (!feof(fp))
						perror("log_replay: fread large record_start");
					result = LOG_ERROR_IO;

					break;
				}

				record_start.key_buffer[record_start.header.key_size] = '\0';

				LogReplayRecord replay_record = {
				    .key = record_start.key_buffer,
				    .header = record_start.header,
				    .offset = (uint32_t)record_file_offset,
				    .record_size = footer.total_size,
				};

				int callback_result = callback(user_data, &replay_record);
				if (callback_result != 0) {
					result = callback_result;

					goto end_replay;
				}

				buffer_pos -= footer.total_size;

				continue;
			}

			if (buffer_pos < footer.total_size) {
				// the record spans across the boundary, we'll get it in the
				// next chunk
				buffer_pos = 0;

				continue;
			}

			char *record_data = buffer_pos + replay_buffer - footer.total_size;
			int callback_result =
			    process_replay_record(record_data,
			                          footer.total_size,
			                          (uint32_t)record_file_offset,
			                          callback,
			                          user_data);

			if (callback_result != 0) {
				result = callback_result;

				goto end_replay;
			}

			buffer_pos -= footer.total_size;
		}

		if (result != 0) {
			break;
		}

		current_file_pos = chunk_start_pos;
	}

end_replay:
	fclose(fp);

	return result;
}