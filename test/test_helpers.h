#ifndef TEST_HELPERS_H
#define TEST_HELPERS_H

#include "log.h"
#include <stdint.h>

extern void *g_shared_mem;
extern int g_fd;

typedef struct ReplayResultNode {
	char *key;
	uint8_t flags;
	uint32_t offset;
	uint64_t create_ts;
	uint64_t update_ts;
	struct ReplayResultNode *next;
} ReplayResultNode;

int test_replay_callback(void *user_data, const LogReplayRecord *record);
void free_replay_results(ReplayResultNode *head);
void assert_lock_is_free(void);

#endif // TEST_HELPERS_H
