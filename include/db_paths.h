#ifndef DB_PATHS_H
#define DB_PATHS_H

/** Initializes the data directory, creating it if it doesn't exist.
 * This must be called once at the start of the program.
 * @param base_path_override If not NULL, this path is used instead of the
 *
 * @return 0 on success, -1 on error.
 */
int paths_init(const char *base_path_override);

/**
 *  Gets the full path to the log file.
 * The caller is responsible for freeing the returned string.
 */
char *get_log_file_path(void);

/** Gets the full path to the shared index file.
 * The caller is responsible for freeing the returned string.
 */
char *get_index_file_path(void);

#endif // DB_PATHS_H
