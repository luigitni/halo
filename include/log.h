#ifndef LOG_H
#define LOG_H

#include "config.h"

#include <stdint.h>
#include <stdio.h>

#define FLAG_NONE 0x00
#define FLAG_DELETED 0x01

typedef enum {
	LOG_SUCCESS = 0,
	LOG_ERROR_IO = -1,
	LOG_ERROR_CORRUPTION = -2,
	LOG_ERROR_TOO_LARGE = -3
} LogResult;

typedef struct __attribute__((packed)) {
	uint64_t create_ts;
	uint64_t update_ts;
	uint32_t record_crc;
	uint8_t flags;
	uint8_t key_size; // MAX_KEY_SIZE is 256
	uint16_t value_size;
} RecordHeader;

typedef struct __attribute__((packed)) {
	uint16_t total_size;
} RecordFooter;

typedef struct {
	const char *key;
	RecordHeader header;
	uint32_t offset;
	uint16_t record_size;
} LogReplayRecord;

typedef int (*log_replay_callback_t)(void *user_data,
                                     const LogReplayRecord *record);

/**
 * Appends a new record to the end of the data log file.
 * This is the primary write operation for the database.
 * @param key The key to write.
 * @param value The value to write. If NULL, a tombstone record is written.
 * @param create_ts The creation timestamp for the record.
 * @param update_ts The update timestamp for the record.
 * @param file_offset_out A pointer to a variable where the starting offset of
 * the new record will be stored on success.
 *
 * @return 0 on success, -1 on error.
 */
LogResult log_append(const char *key,
                     const char *value,
                     uint64_t create_ts,
                     uint64_t update_ts,
                     uint32_t *file_offset_out,
                     uint16_t *record_size_out);

/**
 * Reads the value for a record at a given offset in the log file.
 * @param fp A FILE pointer to the open log file.
 * @param offset The starting offset of the record.
 * @param value_out A pointer to a char* that will be allocated and filled with
 * the value. The caller is responsible for freeing this memory.
 * @param value_len_out A pointer to a size_t where the length of the value will
 * be stored.
 *
 * @return 0 on success, -1 on standard error, -2 on CRC mismatch/corruption.
 */
LogResult log_read_value_at_offset(FILE *fp,
                                   uint32_t offset,
                                   uint16_t record_size,
                                   char **value_out,
                                   size_t *value_len_out);

LogResult log_replay(log_replay_callback_t callback, void *user_data);

#endif // LOG_H