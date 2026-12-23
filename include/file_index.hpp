#ifndef OS_SEARCH_FILE_INDEX_HPP
#define OS_SEARCH_FILE_INDEX_HPP

#include "result_collector.hpp"
#include "sync_utils.hpp"
#include "types.hpp"
#include <atomic>
#include <pthread.h>
#include <string>
#include <vector>

namespace os_search {

struct IndexStatus {
    bool is_indexing = false;
    bool is_ready = false;
    std::string root_path;
    uint64_t total_files = 0;
    uint64_t total_dirs = 0;
    double elapsed_ms = 0.0;
};

/**
 * Thread-safe Background File Indexer.
 * Uses a dedicated POSIX thread (pthread_t) to traverse the filesystem
 * asynchronously and a pthread_rwlock_t to allow concurrent read queries
 * without blocking while batch-committing new entries.
 */
class FileIndex {
public:
    FileIndex() = default;
    ~FileIndex();

    FileIndex(const FileIndex&) = delete;
    FileIndex& operator=(const FileIndex&) = delete;

    bool start_indexing(const std::string& root_path, bool include_hidden = false);
    void stop_indexing();
    void wait_until_ready();

    IndexStatus status() const;
    std::vector<FileEntry> query_entries(const SearchQuery& query) const;
    void clear();

private:
    static void* indexer_entry(void* arg);
    void run_indexer();
    void flush_batch(std::vector<FileEntry>& batch);

    mutable RWLock rwlock_;
    std::vector<FileEntry> entries_;

    std::string root_path_;
    bool include_hidden_ = false;

    pthread_t thread_{};
    bool thread_active_ = false;

    std::atomic<bool> is_indexing_{false};
    std::atomic<bool> is_ready_{false};
    std::atomic<bool> stop_requested_{false};
    std::atomic<uint64_t> total_files_{0};
    std::atomic<uint64_t> total_dirs_{0};
    std::atomic<double> elapsed_ms_{0.0};
};

} // namespace os_search

#endif // OS_SEARCH_FILE_INDEX_HPP
