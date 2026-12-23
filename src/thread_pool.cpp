#include "thread_pool.hpp"
#include <algorithm>
#include <stdexcept>

namespace os_search {

ThreadPool::ThreadPool(size_t num_threads) {
    if (num_threads == 0) {
        num_threads = 1;
    }
    start_workers(num_threads);
}

ThreadPool::~ThreadPool() {
    shutdown();
}

void ThreadPool::start_workers(size_t count) {
    MutexLock lock(queue_mutex_);
    stopping_ = false;
    for (size_t i = 0; i < count; ++i) {
        pthread_t tid;
        int rc = pthread_create(&tid, nullptr, &ThreadPool::worker_entry, this);
        if (rc != 0) {
            throw std::runtime_error("pthread_create failed in ThreadPool");
        }
        workers_.push_back(tid);
    }
}

void* ThreadPool::worker_entry(void* arg) {
    auto* pool = static_cast<ThreadPool*>(arg);
    pool->worker_loop();
    return nullptr;
}

void ThreadPool::worker_loop() {
    while (true) {
        std::function<void()> task;
        {
            MutexLock lock(queue_mutex_);
            while (tasks_.empty() && !stopping_) {
                work_cond_.wait(queue_mutex_);
            }
            if (stopping_ && tasks_.empty()) {
                return;
            }
            task = std::move(tasks_.front());
            tasks_.pop_front();
            ++active_count_;
        }

        if (task) {
            task();
        }

        {
            MutexLock lock(queue_mutex_);
            --active_count_;
            if (tasks_.empty() && active_count_ == 0) {
                done_cond_.broadcast();
            }
        }
    }
}

void ThreadPool::enqueue(std::function<void()> task) {
    {
        MutexLock lock(queue_mutex_);
        if (stopping_) {
            return;
        }
        tasks_.push_back(std::move(task));
    }
    work_cond_.signal();
}

void ThreadPool::wait_all() {
    MutexLock lock(queue_mutex_);
    while (!tasks_.empty() || active_count_ > 0) {
        done_cond_.wait(queue_mutex_);
    }
}

void ThreadPool::clear_pending() {
    MutexLock lock(queue_mutex_);
    tasks_.clear();
    if (active_count_ == 0) {
        done_cond_.broadcast();
    }
}

void ThreadPool::shutdown() {
    std::vector<pthread_t> to_join;
    {
        MutexLock lock(queue_mutex_);
        if (stopping_ && workers_.empty()) {
            return;
        }
        stopping_ = true;
        to_join.swap(workers_);
    }
    work_cond_.broadcast();

    for (pthread_t tid : to_join) {
        pthread_join(tid, nullptr);
    }
}

void ThreadPool::resize(size_t num_threads) {
    if (num_threads == 0) {
        num_threads = 1;
    }
    wait_all();
    if (num_threads == thread_count()) {
        return;
    }
    shutdown();
    start_workers(num_threads);
}

size_t ThreadPool::thread_count() const {
    MutexLock lock(queue_mutex_);
    return workers_.size();
}

size_t ThreadPool::pending_tasks() const {
    MutexLock lock(queue_mutex_);
    return tasks_.size();
}

size_t ThreadPool::active_tasks() const {
    MutexLock lock(queue_mutex_);
    return active_count_;
}

} // namespace os_search
