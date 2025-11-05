#include "api.h"
#include "test_helpers.h"
#include "unity.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

// This test suite verifies the end-to-end lifecycle of keys in the database,
// ensuring that the API layer correctly orchestrates the log and index modules.
void test_e2e_set_get_update_delete_workflow(void) {
	int result;
	char *value_out = NULL;
	uint64_t create_ts_1, update_ts_1;
	uint64_t create_ts_2, update_ts_2;

	// 1. SET a new key
	result = halo_set(g_shared_mem, "e2e_key", "initial_value");
	TEST_ASSERT_EQUAL_INT_MESSAGE(0, result, "Failed on initial set");

	// 2. GET the key and verify its value
	result = halo_get(g_shared_mem, "e2e_key", &value_out);
	TEST_ASSERT_EQUAL_INT_MESSAGE(
	    0, result, "Failed to get key after initial set");
	TEST_ASSERT_EQUAL_STRING("initial_value", value_out);
	free(value_out);
	value_out = NULL;

	// 3. Get Timestamps and verify they are the same
	result = halo_ts(g_shared_mem, "e2e_key", &create_ts_1, &update_ts_1);
	TEST_ASSERT_EQUAL_INT_MESSAGE(
	    0, result, "Failed to get timestamps after initial set");
	TEST_ASSERT_EQUAL_UINT64(create_ts_1, update_ts_1);
	TEST_ASSERT_TRUE(create_ts_1 > 0);

	// Sleep briefly to ensure the next timestamp is different
	struct timespec sleep_d = {0};
	sleep_d.tv_nsec = 2000;
	nanosleep(&sleep_d, NULL);

	// 4. UPDATE the key with a new value
	result = halo_set(g_shared_mem, "e2e_key", "updated_value");
	TEST_ASSERT_EQUAL_INT_MESSAGE(0, result, "Failed on update set");

	// 5. GET the key again and verify the new value
	result = halo_get(g_shared_mem, "e2e_key", &value_out);
	TEST_ASSERT_EQUAL_INT_MESSAGE(0, result, "Failed to get key after update");
	TEST_ASSERT_EQUAL_STRING("updated_value", value_out);
	free(value_out);
	value_out = NULL;

	// 6. Get Timestamps again
	result = halo_ts(g_shared_mem, "e2e_key", &create_ts_2, &update_ts_2);
	TEST_ASSERT_EQUAL_INT_MESSAGE(
	    0, result, "Failed to get timestamps after update");

	// Verify create_ts is unchanged and update_ts has increased
	TEST_ASSERT_EQUAL_UINT64(create_ts_1, create_ts_2);
	TEST_ASSERT_GREATER_THAN_UINT64(update_ts_1, update_ts_2);

	// 7. DELETE the key
	result = halo_delete(g_shared_mem, "e2e_key");
	TEST_ASSERT_EQUAL_INT_MESSAGE(0, result, "Failed to delete key");

	// 8. GET the key and verify it's not found
	result = halo_get(g_shared_mem, "e2e_key", &value_out);
	TEST_ASSERT_EQUAL_INT_MESSAGE(
	    -1, result, "Key should not be found after delete");
}
