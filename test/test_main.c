#include "db_paths.h"
#include "log.h"
#include "shared_index.h"
#include "test_helpers.h"
#include "unity.h"

#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

void *g_shared_mem = NULL;
int g_fd = -1;

static char g_test_dir_template[] = "/tmp/halo_test_XXXXXX";

int test_replay_callback(void *user_data, const LogReplayRecord *record) {
	ReplayResultNode **head_ptr = (ReplayResultNode **)user_data;
	ReplayResultNode *new_node = malloc(sizeof(ReplayResultNode));

	new_node->key = malloc(record->header.key_size + 1);
	memcpy(new_node->key, record->key, record->header.key_size);
	new_node->key[record->header.key_size] = '\0';
	new_node->flags = record->header.flags;
	new_node->create_ts = record->header.create_ts;
	new_node->update_ts = record->header.update_ts;
	new_node->offset = record->offset;

	new_node->next = *head_ptr;
	*head_ptr = new_node;

	return 0;
}

void free_replay_results(ReplayResultNode *head) {
	while (head) {
		ReplayResultNode *next = head->next;
		free(head->key);
		free(head);
		head = next;
	}
}

void assert_lock_is_free(void) {
	SharedMemoryHeader *header = (SharedMemoryHeader *)g_shared_mem;
	struct timespec timeout;

	const long timeout_ns = 100000000; // 100ms

	clock_gettime(CLOCK_REALTIME, &timeout);

	timeout.tv_nsec += timeout_ns;
	if (timeout.tv_nsec >= timeout_ns) {
		timeout.tv_sec++;
		timeout.tv_nsec -= timeout_ns;
	}

	int lock_result = pthread_rwlock_timedwrlock(&header->lock, &timeout);

	if (lock_result == 0) {
		pthread_rwlock_unlock(&header->lock);
	} else {
		TEST_FAIL_MESSAGE(
		    "Failed to acquire lock: function under test did not release it.");
	}
}

void setUp(void) {
	char *temp_dir_name = mkdtemp(g_test_dir_template);
	TEST_ASSERT_NOT_NULL(temp_dir_name);

	int path_ok = paths_init(temp_dir_name);
	TEST_ASSERT_EQUAL_INT(0, path_ok);

	g_shared_mem = index_open(&g_fd);
	TEST_ASSERT_NOT_NULL(g_shared_mem);
	TEST_ASSERT_NOT_EQUAL(-1, g_fd);
}

void tearDown(void) {
	if (g_shared_mem != NULL) {
		index_close(g_fd, g_shared_mem);
	}

	g_shared_mem = NULL;
	g_fd = -1;

	char *log_path = get_log_file_path();
	char *index_path = get_index_file_path();

	if (log_path) {
		unlink(log_path);
	}

	if (index_path) {
		unlink(index_path);
	}

	if (g_test_dir_template[0] != '\0' &&
	    strstr(g_test_dir_template, "/tmp/halo_test_") != NULL) {
		rmdir(g_test_dir_template);
	}

	strcpy(g_test_dir_template, "/tmp/halo_test_XXXXXX");
}

/**
 * --- log tests ---
 */

void test_index_open_creates_and_initialises(void);
void test_index_upsert_succeeds_on_new_key(void);
void test_index_upsert_fails_with_key_too_large(void);
void test_index_upsert_fails_when_capacity_is_full(void);
void test_index_find_succeeds(void);
void test_index_upsert_updates_existing_key(void);
void test_index_delete_succeeds(void);

void test_log_append_writes_correct_format(void);
void test_log_append_handles_deletes(void);
void test_log_read_detects_corruption(void);
void test_log_replay_reads_records_in_reverse_order(void);
void test_log_replay_handles_record_spanning_chunk_boundary(void);

void test_index_rebuilds_correctly_after_unclean_shutdown(void);

void test_e2e_set_get_update_delete_workflow(void);

int main(void) {
	UNITY_BEGIN();

	RUN_TEST(test_index_open_creates_and_initialises);
	RUN_TEST(test_index_upsert_succeeds_on_new_key);
	RUN_TEST(test_index_upsert_fails_with_key_too_large);
	RUN_TEST(test_index_upsert_fails_when_capacity_is_full);
	RUN_TEST(test_index_find_succeeds);
	RUN_TEST(test_index_upsert_updates_existing_key);
	RUN_TEST(test_index_delete_succeeds);

	RUN_TEST(test_log_append_writes_correct_format);
	RUN_TEST(test_log_append_handles_deletes);
	RUN_TEST(test_log_read_detects_corruption);
	RUN_TEST(test_log_replay_reads_records_in_reverse_order);
	RUN_TEST(test_log_replay_handles_record_spanning_chunk_boundary);

	RUN_TEST(test_index_rebuilds_correctly_after_unclean_shutdown);

	RUN_TEST(test_e2e_set_get_update_delete_workflow);

	return UNITY_END();
}