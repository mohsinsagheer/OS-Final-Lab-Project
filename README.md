# Multithreaded File Search Engine (POSIX / pthreads)

An advanced, modular **Multithreaded File Search Engine** built in **C++17 on Linux** using **POSIX Threads (`pthreads`)**, **Mutexes**, **Condition Variables**, **Reader-Writer Locks**, and **POSIX Semaphores**.

Designed as an Operating Systems semester project, it demonstrates concurrent recursive filesystem traversal, thread-safe result collection, background indexing, cooperative pause/resume/cancel state management, CPU utilization accounting, and single-thread vs. multithread performance benchmarking.

---

## Key Features

- **Recursive Multithreaded Search**: Dynamically distributes subdirectory traversal and file scanning across a configurable POSIX `ThreadPool`.
- **Dual Search Modes**:
  - **Filename Search**: Fast pattern matching on file names.
  - **Content Search**: Line-by-line scanning with line numbers, match previews, and automatic binary-file skipping (`\0` probe).
  - **Combined (`both`) Mode**: Matches either filename or file content.
- **Metadata Filters**: Filter by extension (`-e .cpp,.h`), file size (`--min-size 1K`, `--max-size 10M`), modification date (`--after YYYY-MM-DD`, `--before YYYY-MM-DD`), hidden files (`--hidden`), and case sensitivity (`-c`).
- **Background File Indexer**: Dedicated `pthread_t` worker scans directories asynchronously into an in-memory index protected by `pthread_rwlock_t` for near-instant metadata/filename queries.
- **Pause / Resume / Cancel Controls**: Real-time interactive hotkeys (`[P]` Pause, `[R]` Resume, `[C]` Cancel) powered by `pthread_mutex_t` and `pthread_cond_t` (zero busy-waiting).
- **Single-Thread vs. Multithread Benchmarking**: Measures wall-clock time, user/system CPU time, CPU utilization %, parallel speedup ($S = T_1 / T_N$), efficiency ($E = S / N$), and throughput across configurable thread counts.
- **Polished Terminal UI + Full CLI**: Interactive ANSI Terminal UI with live progress spinner, paginated result browser, and full command-line flags for scripting.

---

## Operating Systems Concepts & Synchronization Design

| OS Concept | POSIX Primitive | Where & Why Used |
| :--- | :--- | :--- |
| **Thread Pool** | `pthread_t` | `ThreadPool` (`src/thread_pool.cpp`) maintains persistent worker threads, avoiding repeated `pthread_create`/`pthread_join` overhead. |
| **Mutual Exclusion** | `pthread_mutex_t` | Protects the `ThreadPool` task queue, `SearchEngine` state machine, and `ResultCollector` (`src/result_collector.cpp`) against data races. |
| **Condition Variables** | `pthread_cond_t` | Used for worker sleep/wakeup, `wait_all()` completion barriers, and zero-CPU-spin `pause()` / `resume()` / `cancel()` signaling. |
| **POSIX Semaphores** | `sem_t` | `SearchEngine::io_semaphore_` (`MAX=64`) bounds concurrent open file descriptors during content scanning to prevent `EMFILE` exhaustion. |
| **Reader-Writer Locks** | `pthread_rwlock_t` | `FileIndex` (`src/file_index.cpp`) allows multiple concurrent reader queries while the background indexer commits batches under a write lock. |
| **Lock-Free Atomics** | `std::atomic<uint64_t>` | `SearchStats` tracks high-frequency counters (`files_scanned`, `dirs_traversed`, `bytes_scanned`) without mutex contention. |
| **Resource Accounting** | `CLOCK_MONOTONIC`, `getrusage()` | `Metrics` (`src/metrics.cpp`) separates wall-clock latency from User and Kernel (System) CPU time. |

### Architecture

```text
OS_LAB_FINAL_PROJECT/
├── Makefile
├── README.md
├── include/
│   ├── types.hpp              # SearchQuery, FileEntry, SearchResult, SearchStats, EngineState
│   ├── sync_utils.hpp         # RAII wrappers: Mutex, CondVar, RWLock, Semaphore
│   ├── thread_pool.hpp        # Configurable POSIX ThreadPool
│   ├── result_collector.hpp   # Thread-safe ResultCollector with sorting & callbacks
│   ├── file_filter.hpp        # Extension, size, date, binary & pattern helpers
│   ├── file_index.hpp         # Background indexer (pthread + pthread_rwlock_t)
│   ├── search_engine.hpp      # Recursive multithreaded search + pause/resume/cancel
│   ├── metrics.hpp            # CPU utilization & benchmark runner
│   └── terminal_ui.hpp        # Interactive ANSI TUI & CLI formatting
├── src/
│   ├── main.cpp               # CLI & TUI entry point
│   ├── thread_pool.cpp
│   ├── result_collector.cpp
│   ├── file_filter.cpp
│   ├── file_index.cpp
│   ├── search_engine.cpp
│   ├── metrics.cpp
│   └── terminal_ui.cpp
├── tests/
│   └── test_suite.cpp         # Unit & concurrency stress tests
└── sample_data/               # Generated sample directory tree for testing
```

---

## Compilation

Requires `g++` (C++17) and `make` on Linux:

```bash
# Build release binary (bin/search_engine)
make

# Build with ThreadSanitizer (-fsanitize=thread) for race-condition verification
make debug

# Generate sample test files in sample_data/
make sample

# Build and run unit & concurrency test suite
make test

# Run single-thread vs. multithread benchmark on sample_data/
make benchmark

# Clean build artifacts
make clean
```

---

## Execution

### 1. Interactive Terminal UI (TUI)

Launch with no arguments (or `--tui`):

```bash
./bin/search_engine
```

Inside the TUI:
- **[1]** Configure Search Query & Filters
- **[2]** Run Live Multithreaded Search (press `P` to Pause, `R` to Resume, `C` to Cancel)
- **[3]** Background Indexer & Instant Indexed Search
- **[4]** Single-Thread vs. Multithread Benchmark
- **[5]** Browse Last Search Results (paginated + sortable by Path, Size, Date)

### 2. Command-Line Interface (CLI)

```bash
# Search for "pthread" in sample_data using 4 threads
./bin/search_engine -d sample_data -q pthread -t 4

# Content-only search filtered by extension and minimum size
./bin/search_engine -d sample_data -q mutex -m content -e .cpp,.h,.txt --min-size 50B -t 4

# Filename search with date filter
./bin/search_engine -d sample_data -q worker -m filename --after 2026-01-01

# Run Single-Thread vs. Multithread Benchmark (1, 2, 4, 8 threads)
./bin/search_engine -d /usr/include -q pthread -m content --benchmark --bench-threads 1,2,4,8

# Build background index and query it
./bin/search_engine -d sample_data -q config --index
```

---

## Testing

Run the automated test suite:

```bash
make test
```

The test suite (`tests/test_suite.cpp`) verifies:
1. **ThreadPool Race-Free Mutex Counter**: 5,000 concurrent increments across 8 threads.
2. **POSIX Semaphore Bounded Concurrency**: Verifies `Semaphore(3)` strictly bounds active workers to `<= 3`.
3. **FileFilter Parsing & Binary Detection**: Size suffixes (`B`, `K`, `M`, `G`), `YYYY-MM-DD` dates, and null-byte binary detection.
4. **Search Consistency (1 vs. 4 Threads)**: Confirms identical sorted results between single-threaded and multithreaded runs.
5. **Extension & Size Metadata Filters**: Validates strict filtering accuracy.
6. **Pause / Resume / Cancel State Machine**: Verifies clean state transitions and thread wakeup.
7. **Background Indexer**: Validates asynchronous `pthread` indexing and `pthread_rwlock_t` queries.
