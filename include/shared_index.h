#ifndef SHARED_INDEX_H
#define SHARED_INDEX_H

#include "config.h"

#include <pthread.h>
#include <stddef.h>
#include <stdint.h>

#define SHARED_MEM_SIZE (16 * 1024 * 1024) // 16MB
#define BUCKET_COUNT 100003

typedef uint32_t shm_offset;

typedef struct {
	shm_offset next; // 8b offset to next node in a collision chain

	uint64_t create_ts; // 8b milliseconds since epoch
	uint64_t update_ts; // 8b milliseconds since epoch

	uint32_t file_offset; // 4b addresses up to 4GB data log file
	uint16_t record_size; // 2b addresses up to 64kb values
	uint16_t key_size;    // 2b actual size of the key

	char key[MAX_KEY_SIZE]; // 256b max size of the key, null terminated
} HashNode;

typedef enum { CLEAN, DIRTY } IndexState;

typedef struct {
	pthread_rwlock_t lock;

	// used for crash consistency checks
	IndexState state;

	// offset to the first available hashnode
	// 0 if none
	shm_offset free_list_head;

	size_t arena_capacity;
	size_t arena_used;

	size_t bucket_count;
	size_t node_count;
} SharedMemoryHeader;

/**
 * IndexRecordData is the domain object used to
 * pass data to and from the index.
 */
typedef struct {
	uint64_t create_ts;
	uint64_t update_ts;
	uint32_t file_offset;
	uint16_t record_size;
} IndexRecordData;

/**
 * @brief Opens and maps the shared memory index file.
 * This function handles both creating and initialising a new index file and
 * mapping an existing one. It is the primary entry point for accessing the
 * shared index.
 * @param fd_out A pointer to an integer where the file descriptor will be
 * stored
 * 
 * @return A pointer to the mapped shared memory region, or NULL on error.
 */
void *index_open(int *fd_out);

/**
 * @brief Unmaps and closes the shared memory index.
 * @param fd the file descriptor of the index file.
 * @param shared_mem A pointer to the mapped shared memory region.
 */
void index_close(int fd, void *shared_mem);

/**
 *Finds a key in the index.
 * The routine acquires a read lock and is thread safe.
 *
 * @param shared_mem a pointer to the shared memory region
 * @param key The key to search for in the index.
 * @param result A pointer to a user-provided struct where the found data
 *will be copied.

 * @return 0 on success, -1 on error
 */
int index_find(void *shared_mem, const char *key, IndexRecordData *result);

/**
 * Atomically inserts or updates a record in the index.
 * This is the preferred method for set operations to avoid race conditions.
 */
int index_upsert(void *shared_mem,
                 const char *key,
                 const IndexRecordData *data);

/**
 * Deletes a key from the index.
 * @param shared_mem A pointer to the shared memory region.
 * @param key The key to delete.
 * 
 * @return 0 on success, -1 if the key was not found.
 */
int index_delete(void *shared_mem, const char *key);

#endif // SHARED_INDEX_H