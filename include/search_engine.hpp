#ifndef OS_SEARCH_SEARCH_ENGINE_HPP
#define OS_SEARCH_SEARCH_ENGINE_HPP

#include "result_collector.hpp"
#include "sync_utils.hpp"
#include "thread_pool.hpp"
#include "types.hpp"
#include <atomic>
#include <ctime>
#include <memory>
#include <string>
#include <sys/resource.h>
#include <sys/stat.h>

namespace os_search {

/**
 * Recursive Multithreaded File Search Engine.
 *
 * OS Concepts Demonstrated:
 *  - POSIX Thread Pool (pthread_t) for concurrent directory traversal & file scanning
 *  - POSIX Mutex & Condition Variable for Pause / Resume / Cancel state machine
 *  - POSIX Semaphore (sem_t) to bound concurrent open file descriptors (EMFILE protection)
 *  - Lock-free atomic counters (SearchStats) + Mutex-protected ResultCollector
 */
class SearchEngine {
public:
    explicit SearchEngine(size_t max_concurrent_io = 64);
    ~SearchEngine();

    SearchEngine(const SearchEngine&) = delete;
    SearchEngine& operator=(const SearchEngine&) = delete;

    // Non-blocking start (for interactive TUI with live progress & pause/resume/cancel)
    bool start_search(const SearchQuery& query);

    // Blocking convenience wrapper (for CLI & benchmarking)
    PerformanceMetrics run_search(const SearchQuery& query);

    void pause();
    void resume();
    void cancel();
    void wait();

    EngineState state() const;
    const SearchStats& stats() const { return stats_; }
    ResultCollector& collector() { return collector_; }
    const ResultCollector& collector() const { return collector_; }
    PerformanceMetrics last_metrics() const;

private:
    bool wait_if_paused();
    void process_directory(const std::string& dir_path, const SearchQuery& query);
    void process_file(const std::string& file_path,
                      const std::string& file_name,
                      const struct stat& st,
                      const SearchQuery& query);
    void task_finished(bool was_cancelled);

    std::unique_ptr<ThreadPool> pool_;
    ResultCollector collector_;
    SearchStats stats_;
    Semaphore io_semaphore_;

    mutable Mutex state_mutex_;
    CondVar state_cond_;
    CondVar done_cond_;
    EngineState state_ = EngineState::IDLE;

    std::atomic<size_t> in_flight_tasks_{0};

    // Timing / resource usage snapshots for the active search
    struct timespec start_wall_{};
    struct rusage start_rusage_{};
    size_t active_threads_ = 1;
    PerformanceMetrics last_metrics_;
};

} // namespace os_search

#endif // OS_SEARCH_SEARCH_ENGINE_HPP
