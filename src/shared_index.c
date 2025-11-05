#include "shared_index.h"
#include "db_paths.h"
#include "log.h"
#include "murmurhash.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define REBUILD_SEEN_SET_SIZE 200003

typedef struct RebuildSetNode {
	char *key;
	struct RebuildSetNode *next;
} RebuildSetNode;

typedef struct {
	void *shared_mem;
	RebuildSetNode **seen_keys_set;
} RebuildState;

static inline void *offset_to_ptr(void *base, shm_offset offset) {
	if (offset == 0) {
		return NULL;
	}

	return (void *)((char *)base + offset);
}

static inline shm_offset *buckets_offset(void *shared_mem) {
	return (shm_offset *)((char *)shared_mem + sizeof(SharedMemoryHeader));
}

static int initialize_new_index(void *mem) {
	SharedMemoryHeader *header = (SharedMemoryHeader *)mem;

	pthread_rwlockattr_t attr;
	if (pthread_rwlockattr_init(&attr) != 0) {
		perror("initialize_new_index: pthread_rwlockattr_init");

		return -1;
	}

	if (pthread_rwlockattr_setpshared(&attr, PTHREAD_PROCESS_SHARED) != 0) {
		perror("initialize_new_index: pthread_rwlockattr_setpshared");
		pthread_rwlockattr_destroy(&attr);

		return -1;
	}

	if (pthread_rwlock_init(&header->lock, &attr) != 0) {
		perror("initialize_new_index: pthread_rwlock_init");
		pthread_rwlockattr_destroy(&attr);

		return -1;
	}

	pthread_rwlockattr_destroy(&attr);

	header->state = CLEAN;
	header->bucket_count = BUCKET_COUNT;
	header->node_count = 0;
	header->arena_used = 0;
	header->free_list_head = 0;

	size_t bucket_array_size = sizeof(shm_offset) * BUCKET_COUNT;
	size_t arena_start = sizeof(SharedMemoryHeader) + bucket_array_size;
	header->arena_capacity = SHARED_MEM_SIZE - arena_start;

	// initialise the memory buckets to 0
	shm_offset *buckets =
	    (shm_offset *)((char *)mem + sizeof(SharedMemoryHeader));
	memset(buckets, 0, bucket_array_size);

	return 0;
}

static inline HashNode *index_find_at_hash(void *shared_mem,
                                           const char *key,
                                           size_t key_len,
                                           uint32_t hash) {
	SharedMemoryHeader *header = (SharedMemoryHeader *)shared_mem;
	shm_offset *buckets = buckets_offset(shared_mem);

	size_t buckets_idx = hash % header->bucket_count;
	shm_offset current_offset = buckets[buckets_idx];

	while (current_offset != 0) {
		HashNode *current_node =
		    (HashNode *)offset_to_ptr(shared_mem, current_offset);

		if (current_node->key_size == key_len &&
		    strncmp(current_node->key, key, key_len) == 0) {

			return current_node;
		}

		current_offset = current_node->next;
	}

	return NULL;
}

static inline int index_insert_at_hash(void *shared_mem,
                                       const char *key,
                                       uint32_t hash,
                                       const IndexRecordData *data) {

	size_t key_len = strlen(key);
	if (key_len > MAX_KEY_SIZE) {
		fprintf(stderr, "Error: key is too long\n");

		return -1;
	}

	SharedMemoryHeader *header = (SharedMemoryHeader *)shared_mem;
	shm_offset *buckets = buckets_offset(shared_mem);

	size_t bucket_idx = hash % header->bucket_count;

	shm_offset new_node_offset = 0;
	HashNode *new_node = NULL;

	if (header->arena_used + sizeof(HashNode) > header->arena_capacity) {
		fprintf(stderr, "Error: database index is full\n");

		return -1;
	}

	size_t bucket_array_size = BUCKET_COUNT * sizeof(shm_offset);
	size_t arena_start_offset = sizeof(SharedMemoryHeader) + bucket_array_size;

	new_node_offset = (shm_offset)(arena_start_offset + header->arena_used);
	new_node = (HashNode *)offset_to_ptr(shared_mem, new_node_offset);
	header->arena_used += sizeof(HashNode);

	new_node->create_ts = data->create_ts;
	new_node->update_ts = data->update_ts;
	new_node->file_offset = data->file_offset;
	new_node->record_size = data->record_size;
	new_node->key_size = key_len;
	strncpy(new_node->key, key, MAX_KEY_SIZE);
	new_node->key[MAX_KEY_SIZE - 1] = '\0';

	new_node->next = buckets[bucket_idx];
	buckets[bucket_idx] = new_node_offset;

	header->node_count++;
	header->state = CLEAN;

	return 0;
}

static int rebuild_callback(void *user_data, const LogReplayRecord *record) {
	RebuildState *state = (RebuildState *)user_data;

	uint32_t hash = murmurhash(record->key, record->header.key_size, 0);
	size_t bucket = hash % REBUILD_SEEN_SET_SIZE;

	RebuildSetNode *current = state->seen_keys_set[bucket];
	while (current) {
		if (strncmp(current->key, record->key, record->header.key_size) == 0) {
			// we have already seen the key. It has been either updated or
			// deleted.

			return 0;
		}

		current = current->next;
	}

	RebuildSetNode *node = malloc(sizeof(RebuildSetNode));
	if (!node) {
		return -1;
	}

	node->key = malloc(record->header.key_size + 1);
	if (!node->key) {
		free(node);

		return -1;
	}

	strncpy(node->key, record->key, record->header.key_size);
	node->key[record->header.key_size] = '\0';

	node->next = state->seen_keys_set[bucket];
	state->seen_keys_set[bucket] = node;

	if (record->header.flags == FLAG_DELETED) {
		return 0;
	}

	IndexRecordData index_record = {
	    .create_ts = record->header.create_ts,
	    .update_ts = record->header.update_ts,
	    .file_offset = record->offset,
	    .record_size = record->record_size,
	};

	int insert_result =
	    index_insert_at_hash(state->shared_mem, node->key, hash, &index_record);

	return insert_result;
}

static int rebuild_index_from_log(void *shared_mem) {
	memset(shared_mem, 0, SHARED_MEM_SIZE);

	if (initialize_new_index(shared_mem) != 0) {
		return -1;
	}

	RebuildState state;
	state.shared_mem = shared_mem;
	state.seen_keys_set =
	    calloc(REBUILD_SEEN_SET_SIZE, sizeof(RebuildSetNode *));
	if (state.seen_keys_set == NULL) {
		perror("rebuild_index_from_log: calloc");

		return -1;
	}

	LogResult replay_result = log_replay(rebuild_callback, &state);

	for (size_t i = 0; i < REBUILD_SEEN_SET_SIZE; i++) {
		RebuildSetNode *current = state.seen_keys_set[i];
		while (current) {
			RebuildSetNode *next = current->next;
			free(current->key);
			free(current);

			current = next;
		}
	}

	free(state.seen_keys_set);

	return replay_result;
}

void *index_open(int *fd_out) {
	char *index_path = get_index_file_path();
	if (index_path == NULL) {

		return NULL;
	}

	int fd = open(index_path, O_RDWR | O_CREAT, 0666);
	if (fd == -1) {
		perror("index_open: open");

		return NULL;
	}

	if (flock(fd, LOCK_EX) == -1) {
		perror("index_open: flock");
		close(fd);

		return NULL;
	}

	struct stat sb;
	if (fstat(fd, &sb) == -1) {
		perror("fstat");
		flock(fd, LOCK_UN);
		close(fd);

		return NULL;
	}

	int is_new_file = (sb.st_size == 0);

	if (is_new_file) {
		if (ftruncate(fd, SHARED_MEM_SIZE) == -1) {
			perror("index_open: ftruncate");
			flock(fd, LOCK_UN);
			close(fd);

			return NULL;
		}
	} else if (sb.st_size != SHARED_MEM_SIZE) {
		fprintf(stderr,
		        "Error: Shared index file has incorrect size. Expected %d got "
		        "%ld\n",
		        SHARED_MEM_SIZE,
		        sb.st_size);

		flock(fd, LOCK_UN);
		close(fd);

		return NULL;
	}

	void *mem =
	    mmap(NULL, SHARED_MEM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);

	if (mem == MAP_FAILED) {
		perror("index_open: mmap");
		flock(fd, LOCK_UN);
		close(fd);

		return NULL;
	}

	SharedMemoryHeader *header = (SharedMemoryHeader *)mem;

	if (is_new_file) {
		if (initialize_new_index(mem) != 0) {
			munmap(mem, SHARED_MEM_SIZE);
			flock(fd, LOCK_UN);
			close(fd);

			return NULL;
		}
	}

	if (flock(fd, LOCK_UN) == -1) {
		perror("index_open: flock unlock");
		close(fd);

		return NULL;
	}

	if (header->state == DIRTY) {
		printf("WARNING: Unclean shutdown detected. Rebuilding index...\n");

		pthread_rwlock_wrlock(&header->lock);

		if (rebuild_index_from_log(mem) != 0) {
			fprintf(stderr, "FATAL: Failed to rebuild index from log.\n");

			pthread_rwlock_unlock(&header->lock);
			munmap(mem, SHARED_MEM_SIZE);
			flock(fd, LOCK_UN);
			close(fd);

			return NULL;
		}

		header->state = CLEAN;
		pthread_rwlock_unlock(&header->lock);
	}

	*fd_out = fd;

	return mem;
}

void index_close(int fd, void *shared_mem) {
	if (shared_mem != NULL) {
		munmap(shared_mem, SHARED_MEM_SIZE);
	}

	if (fd != -1) {
		close(fd);
	}
}

int index_find(void *shared_mem, const char *key, IndexRecordData *out) {
	SharedMemoryHeader *header = (SharedMemoryHeader *)shared_mem;
	int result = -1;

	pthread_rwlock_rdlock(&header->lock);

	size_t key_len = strlen(key);
	uint32_t hash = murmurhash(key, key_len, 0);

	HashNode *node = index_find_at_hash(shared_mem, key, key_len, hash);

	if (node != NULL) {
		out->create_ts = node->create_ts;
		out->update_ts = node->update_ts;
		out->file_offset = node->file_offset;
		out->record_size = node->record_size;

		result = 0;
	}

	pthread_rwlock_unlock(&header->lock);

	return result;
}

int index_upsert(void *shared_mem,
                 const char *key,
                 const IndexRecordData *data) {
	SharedMemoryHeader *header = (SharedMemoryHeader *)shared_mem;
	int result = -1;

	size_t key_len = strlen(key);
	if (key_len > MAX_KEY_SIZE) {
		fprintf(stderr, "Error: key is too long\n.");

		return result;
	}

	uint32_t hash = murmurhash(key, key_len, 0);

	pthread_rwlock_wrlock(&header->lock);
	header->state = DIRTY;

	HashNode *node = index_find_at_hash(shared_mem, key, key_len, hash);
	// update the node if found
	if (node != NULL) {
		node->file_offset = data->file_offset;
		node->update_ts = data->update_ts;
		node->record_size = data->record_size;

		result = 0;
	} else {
		shm_offset new_node_offset = 0;
		HashNode *new_node = NULL;

		// try to reuse a node from the freelist.
		if (header->free_list_head != 0) {
			new_node_offset = header->free_list_head;
			new_node = (HashNode *)offset_to_ptr(shared_mem, new_node_offset);
			header->free_list_head = new_node->next; // pop from the list
		} else {
			// no freelist nodes available, try to allocate
			if (header->arena_used + sizeof(HashNode) >
			    header->arena_capacity) {
				fprintf(stderr, "Error: database index is full\n");
			} else {
				size_t bucket_array_size = BUCKET_COUNT * sizeof(shm_offset);
				size_t arena_start_offset =
				    sizeof(SharedMemoryHeader) + bucket_array_size;

				new_node_offset =
				    (shm_offset)(arena_start_offset + header->arena_used);
				new_node =
				    (HashNode *)offset_to_ptr(shared_mem, new_node_offset);
				header->arena_used += sizeof(HashNode);
			}
		}

		// we have a new node, set it and update the books.
		if (new_node) {
			shm_offset *buckets = buckets_offset(shared_mem);
			size_t bucket_idx = hash % header->bucket_count;

			new_node->create_ts = data->create_ts;
			new_node->update_ts = data->update_ts;
			new_node->file_offset = data->file_offset;
			new_node->record_size = data->record_size;
			new_node->key_size = key_len;
			strncpy(new_node->key, key, key_len + 1);
			new_node->key[key_len] = '\0';

			new_node->next = buckets[bucket_idx];
			buckets[bucket_idx] = new_node_offset;

			header->node_count++;
			header->state = CLEAN;

			result = 0;
		}
	}

	header->state = CLEAN;
	pthread_rwlock_unlock(&header->lock);

	return result;
}

int index_delete(void *shared_mem, const char *key) {
	SharedMemoryHeader *header = (SharedMemoryHeader *)shared_mem;
	shm_offset *buckets = buckets_offset(shared_mem);

	size_t key_len = strlen(key);
	int result = -1;

	pthread_rwlock_wrlock(&header->lock);
	header->state = DIRTY;

	uint32_t hash = murmurhash(key, key_len, 0);
	size_t bucket_idx = hash % header->bucket_count;

	shm_offset current_offset = buckets[bucket_idx];
	shm_offset *predecessor_next_ptr = &buckets[bucket_idx];

	while (current_offset != 0) {
		HashNode *node = (HashNode *)offset_to_ptr(shared_mem, current_offset);

		if (node->key_size == key_len &&
		    strncmp(node->key, key, key_len) == 0) {
			*predecessor_next_ptr = node->next;

			node->next = header->free_list_head;
			header->free_list_head = current_offset;
			header->node_count--;

			result = 0;

			break;
		}

		predecessor_next_ptr = &node->next;
		current_offset = node->next;
	}

	header->state = CLEAN;
	pthread_rwlock_unlock(&header->lock);

	return result;
}
