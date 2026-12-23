#ifndef OS_SEARCH_SYNC_UTILS_HPP
#define OS_SEARCH_SYNC_UTILS_HPP

#include <cerrno>
#include <cstring>
#include <pthread.h>
#include <semaphore.h>
#include <stdexcept>
#include <string>
#include <ctime>

namespace os_search {

/**
 * RAII wrapper around POSIX pthread_mutex_t.
 */
class Mutex {
public:
    Mutex() {
        int rc = pthread_mutex_init(&mutex_, nullptr);
        if (rc != 0) {
            throw std::runtime_error(std::string("pthread_mutex_init failed: ") + std::strerror(rc));
        }
    }

    ~Mutex() {
        pthread_mutex_destroy(&mutex_);
    }

    Mutex(const Mutex&) = delete;
    Mutex& operator=(const Mutex&) = delete;

    void lock() {
        int rc = pthread_mutex_lock(&mutex_);
        if (rc != 0) {
            throw std::runtime_error(std::string("pthread_mutex_lock failed: ") + std::strerror(rc));
        }
    }

    bool try_lock() {
        return pthread_mutex_trylock(&mutex_) == 0;
    }

    void unlock() {
        pthread_mutex_unlock(&mutex_);
    }

    pthread_mutex_t* native_handle() { return &mutex_; }

private:
    pthread_mutex_t mutex_;
};

/**
 * Scoped RAII lock guard for Mutex.
 */
class MutexLock {
public:
    explicit MutexLock(Mutex& m) : mutex_(m) { mutex_.lock(); }
    ~MutexLock() { mutex_.unlock(); }

    MutexLock(const MutexLock&) = delete;
    MutexLock& operator=(const MutexLock&) = delete;

private:
    Mutex& mutex_;
};

/**
 * RAII wrapper around POSIX pthread_cond_t.
 */
class CondVar {
public:
    CondVar() {
        int rc = pthread_cond_init(&cond_, nullptr);
        if (rc != 0) {
            throw std::runtime_error(std::string("pthread_cond_init failed: ") + std::strerror(rc));
        }
    }

    ~CondVar() {
        pthread_cond_destroy(&cond_);
    }

    CondVar(const CondVar&) = delete;
    CondVar& operator=(const CondVar&) = delete;

    void wait(Mutex& m) {
        pthread_cond_wait(&cond_, m.native_handle());
    }

    bool timed_wait_ms(Mutex& m, unsigned long ms) {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_sec += static_cast<time_t>(ms / 1000);
        ts.tv_nsec += static_cast<long>((ms % 1000) * 1000000L);
        if (ts.tv_nsec >= 1000000000L) {
            ts.tv_sec += 1;
            ts.tv_nsec -= 1000000000L;
        }
        int rc = pthread_cond_timedwait(&cond_, m.native_handle(), &ts);
        return rc != ETIMEDOUT;
    }

    void signal() {
        pthread_cond_signal(&cond_);
    }

    void broadcast() {
        pthread_cond_broadcast(&cond_);
    }

private:
    pthread_cond_t cond_;
};

/**
 * RAII wrapper around POSIX pthread_rwlock_t.
 * Allows multiple concurrent readers or one exclusive writer.
 */
class RWLock {
public:
    RWLock() {
        int rc = pthread_rwlock_init(&rwlock_, nullptr);
        if (rc != 0) {
            throw std::runtime_error(std::string("pthread_rwlock_init failed: ") + std::strerror(rc));
        }
    }

    ~RWLock() {
        pthread_rwlock_destroy(&rwlock_);
    }

    RWLock(const RWLock&) = delete;
    RWLock& operator=(const RWLock&) = delete;

    void read_lock() { pthread_rwlock_rdlock(&rwlock_); }
    void write_lock() { pthread_rwlock_wrlock(&rwlock_); }
    void unlock() { pthread_rwlock_unlock(&rwlock_); }

private:
    pthread_rwlock_t rwlock_;
};

class ReadLock {
public:
    explicit ReadLock(RWLock& rw) : rw_(rw) { rw_.read_lock(); }
    ~ReadLock() { rw_.unlock(); }
    ReadLock(const ReadLock&) = delete;
    ReadLock& operator=(const ReadLock&) = delete;
private:
    RWLock& rw_;
};

class WriteLock {
public:
    explicit WriteLock(RWLock& rw) : rw_(rw) { rw_.write_lock(); }
    ~WriteLock() { rw_.unlock(); }
    WriteLock(const WriteLock&) = delete;
    WriteLock& operator=(const WriteLock&) = delete;
private:
    RWLock& rw_;
};

/**
 * RAII wrapper around POSIX unnamed semaphore (sem_t).
 */
class Semaphore {
public:
    explicit Semaphore(unsigned int initial_value = 0) {
        if (sem_init(&sem_, 0, initial_value) != 0) {
            throw std::runtime_error(std::string("sem_init failed: ") + std::strerror(errno));
        }
    }

    ~Semaphore() {
        sem_destroy(&sem_);
    }

    Semaphore(const Semaphore&) = delete;
    Semaphore& operator=(const Semaphore&) = delete;

    void wait() {
        while (sem_wait(&sem_) != 0) {
            if (errno == EINTR) continue;
            throw std::runtime_error(std::string("sem_wait failed: ") + std::strerror(errno));
        }
    }

    bool try_wait() {
        return sem_trywait(&sem_) == 0;
    }

    void post() {
        if (sem_post(&sem_) != 0) {
            throw std::runtime_error(std::string("sem_post failed: ") + std::strerror(errno));
        }
    }

    int value() const {
        int val = 0;
        sem_getvalue(const_cast<sem_t*>(&sem_), &val);
        return val;
    }

private:
    sem_t sem_;
};

/**
 * Scoped Semaphore permit guard (acquire on construct, release on destruct).
 */
class SemaphoreGuard {
public:
    explicit SemaphoreGuard(Semaphore& sem) : sem_(sem) { sem_.wait(); }
    ~SemaphoreGuard() { sem_.post(); }
    SemaphoreGuard(const SemaphoreGuard&) = delete;
    SemaphoreGuard& operator=(const SemaphoreGuard&) = delete;
private:
    Semaphore& sem_;
};

} // namespace os_search

#endif // OS_SEARCH_SYNC_UTILS_HPP
