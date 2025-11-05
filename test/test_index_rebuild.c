#include "db_paths.h"
#include "log.h"
#include "shared_index.h"
#include "test_helpers.h"
#include "unity.h"

#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

void test_index_rebuilds_correctly_after_unclean_shutdown(void) {
	uint32_t offset;
	uint16_t size;
	log_append("key1", "val1_a", 100, 100, &offset, &size);
	log_append("key2", "val2", 110, 110, &offset, &size);
	log_append("key1", "val1_b", 100, 120, &offset, &size); // Update key1
	log_append("key3", "val3", 130, 130, &offset, &size);
	log_append("key2", NULL, 110, 140, &offset, &size); // Delete key2

	int fd = -1;
	void *mem = index_open(&fd);
	TEST_ASSERT_NOT_NULL(mem);

	SharedMemoryHeader *header = (SharedMemoryHeader *)mem;
	header->state = DIRTY;

	munmap(mem, SHARED_MEM_SIZE);
	close(fd);

	fd = -1;
	mem = index_open(&fd);
	TEST_ASSERT_NOT_NULL(mem);

	header = (SharedMemoryHeader *)mem;
	TEST_ASSERT_EQUAL_INT(CLEAN, header->state);

	TEST_ASSERT_EQUAL_INT(2, header->node_count);

	IndexRecordData out;

	int find_res = index_find(mem, "key1", &out);
	TEST_ASSERT_EQUAL_INT_MESSAGE(
	    0, find_res, "key1 should be found after rebuild");
	TEST_ASSERT_EQUAL_UINT64(120, out.update_ts);

	find_res = index_find(mem, "key2", &out);
	TEST_ASSERT_EQUAL_INT_MESSAGE(
	    -1, find_res, "key2 should NOT be found after rebuild");

	find_res = index_find(mem, "key3", &out);
	TEST_ASSERT_EQUAL_INT_MESSAGE(
	    0, find_res, "key3 should be found after rebuild");
	TEST_ASSERT_EQUAL_UINT64(130, out.update_ts);

	index_close(fd, mem);
}
