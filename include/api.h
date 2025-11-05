#ifndef API_H
#define API_H

#include <stdint.h>

/**
 * Sets or updates a key with a given value.
 * @param mem A pointer to the shared memory index.
 * @param key The key to set.
 * @param value The value to associate with the key.
 * @return 0 on success, -1 on failure.
 */
int halo_set(void *mem, const char *key, const char *value);

/**
 * Retrieves the value for a given key.
 * @param mem A pointer to the shared memory index.
 * @param key The key to get.
 * @param value_out A pointer to a char* that will be allocated and filled with
 * the value. The caller is responsible for freeing this memory.
 * @return 0 on success, -1 if the key is not found or an error occurs.
 */
int halo_get(void *mem, const char *key, char **value_out);

/**
 * Deletes a key from the database.
 * @param mem A pointer to the shared memory index.
 * @param key The key to delete.
 * @return 0 on success, -1 if the key is not found or an error occurs.
 */
int halo_delete(void *mem, const char *key);

/**
 * Retrieves the creation and update timestamps for a key.
 * @param mem A pointer to the shared memory index.
 * @param key The key to query.
 * @param create_ts_out A pointer to a uint64_t to store the creation timestamp.
 * @param update_ts_out A pointer to a uint64_t to store the update timestamp.
 * @return 0 on success, -1 if the key is not found or an error occurs.
 */
int halo_ts(void *mem,
            const char *key,
            uint64_t *create_ts_out,
            uint64_t *update_ts_out);

#endif // API_H
