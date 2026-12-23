#ifndef OS_SEARCH_THREAD_POOL_HPP
#define OS_SEARCH_THREAD_POOL_HPP

#include "sync_utils.hpp"
#include <cstddef>
#include <deque>
#include <functional>
#include <pthread.h>
#include <vector>

namespace os_search {

/**
 * Custom POSIX Thread Pool built with pthread_t, pthread_mutex_t, and pthread_cond_t.
 * Supports recursive task submission (workers may enqueue child tasks),
 * wait_all() synchronization, pending queue clearing on cancel, and runtime resizing.
 */
class ThreadPool {
public:
    explicit ThreadPool(size_t num_threads = 4);
    ~ThreadPool();

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    void enqueue(std::function<void()> task);
    void wait_all();
    void clear_pending();
    void resize(size_t num_threads);
    void shutdown();

    size_t thread_count() const;
    size_t pending_tasks() const;
    size_t active_tasks() const;

private:
    static void* worker_entry(void* arg);
    void worker_loop();
    void start_workers(size_t count);

    mutable Mutex queue_mutex_;
    CondVar work_cond_;
    CondVar done_cond_;

    std::vector<pthread_t> workers_;
    std::deque<std::function<void()>> tasks_;

    size_t active_count_ = 0;
    bool stopping_ = false;
};

} // namespace os_search

#endif // OS_SEARCH_THREAD_POOL_HPP
