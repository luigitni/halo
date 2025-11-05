#include "shared_index.h"
#include "test_helpers.h"
#include "unity.h"

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static void upsert_test_record(const char *key,
                               uint64_t create_ts,
                               uint64_t update_ts,
                               uint32_t offset,
                               uint16_t size) {
	IndexRecordData record = {
	    .create_ts = create_ts,
	    .update_ts = update_ts,
	    .file_offset = offset,
	    .record_size = size,
	};

	int result = index_upsert(g_shared_mem, key, &record);
	TEST_ASSERT_EQUAL_INT(0, result);
}

void test_index_open_creates_and_initialises(void) {
	struct stat sb;

	TEST_ASSERT_EQUAL_INT(0, fstat(g_fd, &sb));
	TEST_ASSERT_EQUAL_INT(SHARED_MEM_SIZE, sb.st_size);

	SharedMemoryHeader *header = (SharedMemoryHeader *)g_shared_mem;
	TEST_ASSERT_EQUAL_INT(0, header->node_count);
	TEST_ASSERT_EQUAL_INT(BUCKET_COUNT, header->bucket_count);
	TEST_ASSERT_EQUAL_INT(0, header->arena_used);
	TEST_ASSERT_EQUAL(header->state, CLEAN);

	shm_offset *buckets =
	    (shm_offset *)((char *)g_shared_mem + sizeof(SharedMemoryHeader));
	for (int i = 0; i < BUCKET_COUNT; i++) {
		TEST_ASSERT_EQUAL_UINT32(0, buckets[i]);
	}

	assert_lock_is_free();
}

void test_index_upsert_succeeds_on_new_key(void) {
	IndexRecordData record = {
	    .create_ts = 12345,
	    .update_ts = 12346,
	    .file_offset = 100,
	    .record_size = 60,
	};

	const char *key = "test-key";

	int result = index_upsert(g_shared_mem, key, &record);
	TEST_ASSERT_EQUAL_INT(result, 0);

	// test that the header is correctly updated
	SharedMemoryHeader *header = (SharedMemoryHeader *)g_shared_mem;
	TEST_ASSERT_EQUAL_INT(header->node_count, 1);
	TEST_ASSERT_TRUE(header->arena_used > 0);

	TEST_ASSERT_EQUAL(header->state, CLEAN);
	assert_lock_is_free();
}

void test_index_upsert_fails_with_key_too_large(void) {
	IndexRecordData record = {
	    .create_ts = 12345,
	    .update_ts = 12346,
	    .file_offset = 100,
	    .record_size = 50,
	};

	char key[MAX_KEY_SIZE + 2];

	memset(key, 'a', sizeof(key));
	key[MAX_KEY_SIZE + 1] = '\0';

	int result = index_upsert(g_shared_mem, key, &record);
	TEST_ASSERT_EQUAL_INT(-1, result);

	SharedMemoryHeader *header = (SharedMemoryHeader *)g_shared_mem;
	TEST_ASSERT_EQUAL_INT(0, header->node_count);
	TEST_ASSERT_EQUAL_INT(0, header->arena_used);

	TEST_ASSERT_EQUAL(header->state, CLEAN);
	assert_lock_is_free();
}

void test_index_upsert_fails_when_capacity_is_full(void) {
	IndexRecordData record = {
	    .create_ts = 12345,
	    .update_ts = 12345,
	    .file_offset = 100,
	    .record_size = 50,
	};

	SharedMemoryHeader *header = (SharedMemoryHeader *)g_shared_mem;
	size_t max_nodes = header->arena_capacity / sizeof(HashNode);

	for (size_t i = 0; i < max_nodes; i++) {
		char key[20];
		sprintf(key, "key_%zu", i);

		int result = index_upsert(g_shared_mem, key, &record);
		TEST_ASSERT_EQUAL_INT_MESSAGE(
		    0, result, "Insert should succeed when space is available");
	}

	TEST_ASSERT_EQUAL_UINT(max_nodes, header->node_count);

	size_t arena_used = header->arena_used;

	int result = index_upsert(g_shared_mem, "my key", &record);
	TEST_ASSERT_EQUAL_INT(-1, result);
	TEST_ASSERT_EQUAL(arena_used, header->arena_used);

	TEST_ASSERT_EQUAL(header->state, CLEAN);
	assert_lock_is_free();
}

void test_index_find_succeeds(void) {
	const char *key = "my key";
	IndexRecordData expected = {
	    .create_ts = 12345,
	    .update_ts = 123456,
	    .file_offset = 50,
	    .record_size = 100,
	};

	upsert_test_record(key,
	                   expected.create_ts,
	                   expected.update_ts,
	                   expected.file_offset,
	                   expected.record_size);

	IndexRecordData out;
	int result = index_find(g_shared_mem, key, &out);

	TEST_ASSERT_EQUAL_INT(0, result);
	TEST_ASSERT_EQUAL_UINT64(expected.create_ts, out.create_ts);
	TEST_ASSERT_EQUAL_UINT64(expected.update_ts, out.update_ts);
	TEST_ASSERT_EQUAL_UINT32(expected.file_offset, out.file_offset);
	TEST_ASSERT_EQUAL_UINT16(expected.record_size, out.record_size);

	SharedMemoryHeader *header = (SharedMemoryHeader *)g_shared_mem;

	TEST_ASSERT_EQUAL(header->state, CLEAN);
	assert_lock_is_free();

	IndexRecordData not_found;
	result = index_find(g_shared_mem, "not existing key", &not_found);
	TEST_ASSERT_EQUAL_INT(-1, result);

	assert_lock_is_free();
}

void test_index_upsert_updates_existing_key(void) {
	const char *key = "my key";
	IndexRecordData record = {
	    .create_ts = 12345,
	    .update_ts = 123456,
	    .file_offset = 50,
	    .record_size = 100,
	};

	SharedMemoryHeader *header = (SharedMemoryHeader *)g_shared_mem;

	upsert_test_record(key,
	                   record.create_ts,
	                   record.update_ts,
	                   record.file_offset,
	                   record.record_size);

	size_t arena_used = header->arena_used;

	record.file_offset = 150;
	record.record_size = 1000;
	record.update_ts = 999999;

	int result = index_upsert(g_shared_mem, key, &record);
	TEST_ASSERT_EQUAL_INT_MESSAGE(
	    0, result, "Expected 0 result when upserting an existing record");

	TEST_ASSERT_EQUAL(header->state, CLEAN);
	assert_lock_is_free();

	TEST_ASSERT_EQUAL_INT(1, header->node_count);
	TEST_ASSERT_EQUAL_INT(arena_used, header->arena_used);

	IndexRecordData out;
	result = index_find(g_shared_mem, key, &out);
	TEST_ASSERT_EQUAL_INT_MESSAGE(
	    0, result, "Expected 0 result when finding the updated record");

	TEST_ASSERT_EQUAL_UINT32(record.file_offset, out.file_offset);
	TEST_ASSERT_EQUAL_UINT16(record.record_size, out.record_size);
	TEST_ASSERT_EQUAL_UINT64(record.update_ts, out.update_ts);
	TEST_ASSERT_EQUAL_UINT64(12345, out.create_ts); // Should not change
}

void test_index_delete_succeeds(void) {
	const char *key = "my key";
	IndexRecordData record = {
	    .create_ts = 12345,
	    .update_ts = 123456,
	    .file_offset = 50,
	    .record_size = 100,
	};

	upsert_test_record(key,
	                   record.create_ts,
	                   record.update_ts,
	                   record.file_offset,
	                   record.record_size);

	int result = index_delete(g_shared_mem, key);
	TEST_ASSERT_EQUAL_INT(0, result);

	SharedMemoryHeader *header = (SharedMemoryHeader *)g_shared_mem;

	TEST_ASSERT_EQUAL_INT(0, header->node_count);
	TEST_ASSERT_EQUAL(header->state, CLEAN);

	assert_lock_is_free();

	IndexRecordData out;
	result = index_find(g_shared_mem, key, &out);
	TEST_ASSERT_EQUAL_INT(-1, result);
}

void test_index_delete_fails_if_no_key(void) {
	const char *key = "my key";

	int result = index_delete(g_shared_mem, key);
	TEST_ASSERT_EQUAL_INT(-1, result);

	SharedMemoryHeader *header = (SharedMemoryHeader *)g_shared_mem;

	TEST_ASSERT_EQUAL(header->state, CLEAN);
	assert_lock_is_free();
}