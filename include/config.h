#ifndef CONFIG_H
#define CONFIG_H

#include <limits.h>
#include <stdint.h>

#define DATA_DIR_NAME ".halo"
#define LOG_FILE_NAME "database.log"
#define SHARED_MEM_FILENAME "index.shm"

/** This is a conservative default that ensures the database is lightweight
 * and portable. In a production environment with known hardware, this could
 * be significantly increased (e.g., to 2GB) to store millions of keys.
 */
#define SHARED_MEM_SIZE (16 * 1024 * 1024) // 16 MB

/** The key is stored directly in the shared memory index. A larger max key size
 * increases the memory footprint of each entry, which in turn reduces the
 * total number of keys that can be stored. This value is a pragmatic choice
 * to keep the index reasonably compact, but it's not a technical limitation
 * if willing to increase the size of the shared memory region accordingly.
 */
#define MAX_KEY_SIZE 256

/**
 * This is an arbitrary design choice to keep the on-disk format compact.
 * It allows the total size of a record to be addressed with a 16-bit integer.
 * The system could be configured to use a 32-bit footer to support
 * larger records without any other changes to the overall design.
 */
#define MAX_RECORD_SIZE UINT16_MAX

#endif // CONFIG_H
