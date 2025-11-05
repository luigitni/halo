# Halo (HAsh + LOg) - a simple bitcask-like key value store

### Architecture
Halo is a persistent key-value store, based on the design principles of [Bitcask](https://riak.com/assets/bitcask-intro.pdf).
It uses an append-only log file for data persistence and a fully in-memory hash index for fast lookups. \
All writes are appended to a single log file on disk to provide fast write performance and avoid random disk access. \
A memory-mapped hash map index stores the location of the latest value for every key. \
The index is guarded by an rwlock shared across processes.

### Usage

#### Compilation

To compile the project, run the `make` command from the root directory. This will build the `halo` executable inside the bin folder.

```sh
make
```

#### Running

The `halo` executable provides a command-line interface to interact with the database.

*   **Set a key-value pair:**
    ```sh
    ./bin/halo set <key> <value>
    ```

*   **Get the value for a key:**
    ```sh
    ./bin/halo get <key>
    ```

*   **Delete a key:**
    ```sh
    ./bin/halo del <key>
    ```

*   **Get the create and update timestamps of a key:**
    ```sh
    ./bin/halo ts <key>
    ```

#### Cleaning

To remove the compiled executable and intermediate object files, run:

```sh
make clean
```

#### Tests

To build and run the complete test suite, run:

```sh
make clean && make test
```

## Limitations
- Crash recovery latency: a write operation happens in two steps: appending to the log and updating the index. If a process crashes in between, the DIRTY flag is set. The next `halo` command to run will detect this and trigger a full index rebuild from the log. 
While this guarantees consistency, this first command will be slow as it pays the recovery cost.

- Locking and deadlocks: the inter-process `pthread_rwlock_t` is not "robust." If a process crashes while holding the write lock, it will not be released, and the database will deadlock until the index.shm file is manually removed.

- Fixed-size index: the shared memory index is a fixed size (16MB - this can be adjusted by setting the `SHARED_MEM_SIZE` variable and recompiling the executable). This imposes a hard limit on the number of unique keys the database can store.

- Hash collisions: the index uses a simple hash table with separate chaining to resolve collisions. As the load factor increases (i.e., many keys hash to the same bucket), performance for all operations on those keys will degrade.

- Record size limits: keys are limited to MAX_KEY_SIZE (255) bytes. The total record size (header, key, value, footer) is limited to 65,535 bytes, as its size is stored in a uint16_t. This implicitly limits the max value size.

- No log compaction: The data log grows indefinitely. Deleted keys and old values are not removed from the log, meaning disk space is not reclaimed. A log compaction mechanism would be required to solve this.

## Future improvements

- Log Compaction: a background process to read the log, build a new, clean log containing only the latest value for each key, and then atomically swap it in.

- Robust locking: replace the pthread_rwlock_t with a robust mutex or explore a custom, lock-free data structure for the index.

- Network daemon: implement an optional daemon mode that wraps the core API in a simple TCP server to turn it into a true database server.

# License
This project is licensed under the [MIT License](https://opensource.org/license/mit)