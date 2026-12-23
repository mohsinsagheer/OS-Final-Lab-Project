#include "file_index.hpp"
#include "file_filter.hpp"
#include <ctime>
#include <deque>
#include <dirent.h>
#include <sys/stat.h>

namespace os_search {

namespace {
double timespec_diff_ms(const struct timespec& start, const struct timespec& end) {
    double s = static_cast<double>(end.tv_sec - start.tv_sec) * 1000.0;
    double ns = static_cast<double>(end.tv_nsec - start.tv_nsec) / 1000000.0;
    return s + ns;
}
} // namespace

FileIndex::~FileIndex() {
    stop_indexing();
}

bool FileIndex::start_indexing(const std::string& root_path, bool include_hidden) {
    stop_indexing();

    {
        WriteLock lock(rwlock_);
        entries_.clear();
        root_path_ = root_path;
        include_hidden_ = include_hidden;
    }

    total_files_.store(0, std::memory_order_relaxed);
    total_dirs_.store(0, std::memory_order_relaxed);
    elapsed_ms_.store(0.0, std::memory_order_relaxed);
    is_ready_.store(false, std::memory_order_release);
    stop_requested_.store(false, std::memory_order_release);
    is_indexing_.store(true, std::memory_order_release);

    if (pthread_create(&thread_, nullptr, &FileIndex::indexer_entry, this) != 0) {
        is_indexing_.store(false, std::memory_order_release);
        return false;
    }
    thread_active_ = true;
    return true;
}

void FileIndex::stop_indexing() {
    if (thread_active_) {
        stop_requested_.store(true, std::memory_order_release);
        pthread_join(thread_, nullptr);
        thread_active_ = false;
    }
    is_indexing_.store(false, std::memory_order_release);
}

void FileIndex::wait_until_ready() {
    if (thread_active_) {
        pthread_join(thread_, nullptr);
        thread_active_ = false;
    }
}

void* FileIndex::indexer_entry(void* arg) {
    auto* self = static_cast<FileIndex*>(arg);
    self->run_indexer();
    return nullptr;
}

void FileIndex::flush_batch(std::vector<FileEntry>& batch) {
    if (batch.empty()) return;
    WriteLock lock(rwlock_);
    entries_.insert(entries_.end(),
                    std::make_move_iterator(batch.begin()),
                    std::make_move_iterator(batch.end()));
    batch.clear();
}

void FileIndex::run_indexer() {
    struct timespec start_ts{};
    clock_gettime(CLOCK_MONOTONIC, &start_ts);

    std::string root;
    bool include_hidden = false;
    {
        ReadLock lock(rwlock_);
        root = root_path_;
        include_hidden = include_hidden_;
    }

    std::deque<std::string> dir_queue;
    dir_queue.push_back(root);

    std::vector<FileEntry> batch;
    batch.reserve(128);

    while (!dir_queue.empty() && !stop_requested_.load(std::memory_order_acquire)) {
        std::string current_dir = std::move(dir_queue.front());
        dir_queue.pop_front();

        DIR* dir = opendir(current_dir.c_str());
        if (!dir) {
            continue;
        }
        total_dirs_.fetch_add(1, std::memory_order_relaxed);

        struct dirent* entry = nullptr;
        while ((entry = readdir(dir)) != nullptr) {
            if (stop_requested_.load(std::memory_order_acquire)) {
                break;
            }
            std::string name = entry->d_name;
            if (name == "." || name == "..") {
                continue;
            }
            if (!include_hidden && FileFilter::is_hidden(name)) {
                continue;
            }

            std::string full_path = current_dir;
            if (!full_path.empty() && full_path.back() != '/') {
                full_path += '/';
            }
            full_path += name;

            struct stat st{};
            if (lstat(full_path.c_str(), &st) != 0) {
                continue;
            }
            if (S_ISLNK(st.st_mode)) {
                continue; // Avoid symlink loops
            }

            if (S_ISDIR(st.st_mode)) {
                dir_queue.push_back(full_path);
            } else if (S_ISREG(st.st_mode)) {
                FileEntry fe;
                fe.path = std::move(full_path);
                fe.name = name;
                fe.extension = FileFilter::get_extension(name);
                fe.size = static_cast<uint64_t>(st.st_size);
                fe.mtime = st.st_mtime;
                fe.is_directory = false;
                batch.push_back(std::move(fe));
                total_files_.fetch_add(1, std::memory_order_relaxed);

                if (batch.size() >= 128) {
                    flush_batch(batch);
                }
            }
        }
        closedir(dir);

        struct timespec now_ts{};
        clock_gettime(CLOCK_MONOTONIC, &now_ts);
        elapsed_ms_.store(timespec_diff_ms(start_ts, now_ts), std::memory_order_relaxed);
    }

    flush_batch(batch);

    struct timespec end_ts{};
    clock_gettime(CLOCK_MONOTONIC, &end_ts);
    elapsed_ms_.store(timespec_diff_ms(start_ts, end_ts), std::memory_order_relaxed);

    if (!stop_requested_.load(std::memory_order_acquire)) {
        is_ready_.store(true, std::memory_order_release);
    }
    is_indexing_.store(false, std::memory_order_release);
}

IndexStatus FileIndex::status() const {
    IndexStatus st;
    st.is_indexing = is_indexing_.load(std::memory_order_acquire);
    st.is_ready = is_ready_.load(std::memory_order_acquire);
    {
        ReadLock lock(rwlock_);
        st.root_path = root_path_;
    }
    st.total_files = total_files_.load(std::memory_order_relaxed);
    st.total_dirs = total_dirs_.load(std::memory_order_relaxed);
    st.elapsed_ms = elapsed_ms_.load(std::memory_order_relaxed);
    return st;
}

std::vector<FileEntry> FileIndex::query_entries(const SearchQuery& query) const {
    std::vector<FileEntry> matches;
    ReadLock lock(rwlock_);
    for (const auto& entry : entries_) {
        if (!FileFilter::matches_entry(entry, query.filter)) {
            continue;
        }
        if (FileFilter::contains_pattern(entry.name, query.pattern, query.case_sensitive)) {
            matches.push_back(entry);
            if (query.max_results > 0 && matches.size() >= query.max_results) {
                break;
            }
        }
    }
    return matches;
}

void FileIndex::clear() {
    stop_indexing();
    WriteLock lock(rwlock_);
    entries_.clear();
    total_files_.store(0, std::memory_order_relaxed);
    total_dirs_.store(0, std::memory_order_relaxed);
    is_ready_.store(false, std::memory_order_release);
}

} // namespace os_search
