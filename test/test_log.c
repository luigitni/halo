#include "db_paths.h"
#include "log.h"
#include "test_helpers.h"
#include "unity.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct ReplayResultNode ReplayResultNode;
extern int test_replay_callback(void *user_data, const LogReplayRecord *record);
extern void free_replay_results(ReplayResultNode *head);

void test_log_append_writes_correct_format(void) {
	const char *test_key = "test_key";
	const char *test_value = "my test value";
	uint64_t test_ts = 123456789;
	uint32_t write_offset = 0;
	uint16_t record_size = 0;

	LogResult result = log_append(
	    test_key, test_value, test_ts, test_ts, &write_offset, &record_size);
	TEST_ASSERT_EQUAL_INT(LOG_SUCCESS, result);
	TEST_ASSERT_EQUAL_UINT32(0, write_offset);

	char *log_path = get_log_file_path();
	TEST_ASSERT_NOT_NULL(log_path);

	FILE *fp = fopen(log_path, "rb");
	TEST_ASSERT_NOT_NULL(fp);

	fseek(fp, write_offset, SEEK_SET);

	RecordHeader header_in;
	fread(&header_in, sizeof(header_in), 1, fp);

	char *key_in[MAX_KEY_SIZE];
	fread(key_in, header_in.key_size, 1, fp);
	key_in[header_in.key_size] = '\0';

	char value_in[65535];
	fread(value_in, header_in.value_size, 1, fp);
	value_in[header_in.value_size] = '\0';

	RecordFooter footer_in;
	fread(&footer_in, sizeof(footer_in), 1, fp);

	fclose(fp);

	TEST_ASSERT_EQUAL_UINT64(test_ts, header_in.create_ts);
	TEST_ASSERT_EQUAL_UINT64(test_ts, header_in.update_ts);
	TEST_ASSERT_EQUAL_UINT8(strlen(test_key), header_in.key_size);
	TEST_ASSERT_EQUAL_UINT16(strlen(test_value), header_in.value_size);
	TEST_ASSERT_EQUAL_STRING(test_key, key_in);
	TEST_ASSERT_EQUAL_STRING(test_value, value_in);

	size_t expected_total_size = sizeof(header_in) + strlen(test_key) +
	                             strlen(test_value) + sizeof(footer_in);
	TEST_ASSERT_EQUAL_UINT16(expected_total_size, footer_in.total_size);
}

void test_log_append_handles_deletes(void) {
	const char *test_key = "deleted_key";
	uint32_t write_offset = 0;
	uint16_t record_size = 0;

	log_append(test_key, NULL, 123, 123, &write_offset, &record_size);

	char *log_path = get_log_file_path();
	TEST_ASSERT_NOT_NULL(log_path);

	FILE *fp = fopen(log_path, "rb");
	RecordHeader header_in;
	fread(&header_in, sizeof(header_in), 1, fp);
	fclose(fp);

	TEST_ASSERT_TRUE(header_in.flags & FLAG_DELETED);
	TEST_ASSERT_EQUAL_UINT16(0, header_in.value_size);
}

void test_log_read_detects_corruption(void) {
	uint32_t write_offset = 0;
	uint16_t record_size = 0;
	log_append("good_key", "good_value", 1, 1, &write_offset, &record_size);

	char *log_path = get_log_file_path();
	TEST_ASSERT_NOT_NULL(log_path);

	FILE *fp = fopen(log_path, "r+b");
	fseek(fp, sizeof(RecordHeader) + 2, SEEK_SET);
	fputc('X', fp);
	fclose(fp);

	fp = fopen(log_path, "rb");
	char *value_out;
	size_t value_len;

	LogResult read_res = log_read_value_at_offset(
	    fp, write_offset, record_size, &value_out, &value_len);
	TEST_ASSERT_EQUAL_INT(LOG_ERROR_CORRUPTION, read_res);

	fclose(fp);
}

void test_log_replay_reads_records_in_reverse_order(void) {
	uint32_t offset;
	uint16_t size;

	// Write a sequence of 5 records
	log_append("key1", "val1_a", 1, 1, &offset, &size); // Record 1
	log_append("key2", "val2", 2, 2, &offset, &size);   // Record 2
	log_append("key1", "val1_b", 1, 3, &offset, &size); // Record 3
	log_append("key3", "val3", 4, 4, &offset, &size);   // Record 4
	log_append("key2", NULL, 2, 5, &offset, &size);     // Record 5 (delete)

	ReplayResultNode *results_head = NULL;
	int result = log_replay(test_replay_callback, &results_head);
	TEST_ASSERT_EQUAL_INT(0, result);

	// The callback prepends to the list, so the final list should be in the
	// same order as the records were written (1, 2, 3, 4, 5).
	ReplayResultNode *current = results_head;

	TEST_ASSERT_NOT_NULL(current);
	TEST_ASSERT_EQUAL_STRING("key1", current->key);
	TEST_ASSERT_EQUAL_UINT64(1, current->create_ts);
	TEST_ASSERT_EQUAL_UINT64(1, current->update_ts);

	current = current->next;
	TEST_ASSERT_NOT_NULL(current);
	TEST_ASSERT_EQUAL_STRING("key2", current->key);
	TEST_ASSERT_EQUAL_UINT64(2, current->create_ts);
	TEST_ASSERT_EQUAL_UINT64(2, current->update_ts);

	current = current->next;
	TEST_ASSERT_NOT_NULL(current);
	TEST_ASSERT_EQUAL_STRING("key1", current->key);
	TEST_ASSERT_EQUAL_UINT64(1, current->create_ts);
	TEST_ASSERT_EQUAL_UINT64(3, current->update_ts);

	current = current->next;
	TEST_ASSERT_NOT_NULL(current);
	TEST_ASSERT_EQUAL_STRING("key3", current->key);
	TEST_ASSERT_EQUAL_UINT64(4, current->create_ts);
	TEST_ASSERT_EQUAL_UINT64(4, current->update_ts);

	current = current->next;
	TEST_ASSERT_NOT_NULL(current);
	TEST_ASSERT_EQUAL_STRING("key2", current->key);
	TEST_ASSERT_EQUAL_UINT64(2, current->create_ts);
	TEST_ASSERT_EQUAL_UINT64(5, current->update_ts);
	TEST_ASSERT_TRUE(current->flags & FLAG_DELETED);

	TEST_ASSERT_NULL(current->next);

	free_replay_results(results_head);
}

void test_log_replay_handles_record_spanning_chunk_boundary(void) {
	uint32_t offset;
	uint16_t size;
	const int boundary_record_size = 100;
	// REPLAY_BUFFER_SIZE is 4096 in config.h
	const int padding_record_size = 4096 - (boundary_record_size / 2);

	char *padding_value = malloc(padding_record_size);
	memset(padding_value, 'p', padding_record_size - 1);
	padding_value[padding_record_size - 1] = '\0';

	log_append("padding_key", padding_value, 1, 1, &offset, &size);
	free(padding_value);

	log_append("boundary_key", "boundary_value", 2, 2, &offset, &size);

	ReplayResultNode *results_head = NULL;
	int result = log_replay(test_replay_callback, &results_head);
	TEST_ASSERT_EQUAL_INT(0, result);

	ReplayResultNode *head = results_head;
	TEST_ASSERT_NOT_NULL(head);
	TEST_ASSERT_EQUAL_STRING("padding_key", head->key);
	TEST_ASSERT_NOT_NULL(head->next);
	TEST_ASSERT_EQUAL_STRING("boundary_key", head->next->key);
	TEST_ASSERT_NULL(head->next->next);

	free_replay_results(results_head);
}