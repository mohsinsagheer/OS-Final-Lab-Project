#include "search_engine.hpp"
#include "file_filter.hpp"
#include "metrics.hpp"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <dirent.h>
#include <fstream>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

namespace os_search {

SearchEngine::SearchEngine(size_t max_concurrent_io)
    : pool_(std::make_unique<ThreadPool>(4)),
      io_semaphore_(static_cast<unsigned int>(max_concurrent_io)) {}

SearchEngine::~SearchEngine() {
    cancel();
    wait();
    if (pool_) {
        pool_->shutdown();
    }
}

bool SearchEngine::start_search(const SearchQuery& query) {
    wait();

    size_t threads = query.num_threads == 0 ? 1 : query.num_threads;
    if (pool_->thread_count() != threads) {
        pool_->resize(threads);
    }

    collector_.clear();
    collector_.set_max_results(query.max_results);
    stats_.reset();

    {
        MutexLock lock(state_mutex_);
        state_ = EngineState::RUNNING;
        active_threads_ = threads;
        clock_gettime(CLOCK_MONOTONIC, &start_wall_);
        getrusage(RUSAGE_SELF, &start_rusage_);
    }

    in_flight_tasks_.store(1, std::memory_order_release);
    pool_->enqueue([this, query]() {
        process_directory(query.root_path, query);
    });

    return true;
}

PerformanceMetrics SearchEngine::run_search(const SearchQuery& query) {
    start_search(query);
    wait();
    return last_metrics();
}

void SearchEngine::pause() {
    MutexLock lock(state_mutex_);
    if (state_ == EngineState::RUNNING) {
        state_ = EngineState::PAUSED;
    }
}

void SearchEngine::resume() {
    MutexLock lock(state_mutex_);
    if (state_ == EngineState::PAUSED) {
        state_ = EngineState::RUNNING;
        state_cond_.broadcast();
    }
}

void SearchEngine::cancel() {
    {
        MutexLock lock(state_mutex_);
        if (state_ == EngineState::RUNNING || state_ == EngineState::PAUSED) {
            state_ = EngineState::CANCELLED;
            state_cond_.broadcast();
        }
    }
    if (pool_) {
        pool_->clear_pending();
    }
}

void SearchEngine::wait() {
    MutexLock lock(state_mutex_);
    while (state_ == EngineState::RUNNING || state_ == EngineState::PAUSED) {
        done_cond_.wait(state_mutex_);
    }
}

EngineState SearchEngine::state() const {
    MutexLock lock(state_mutex_);
    return state_;
}

PerformanceMetrics SearchEngine::last_metrics() const {
    MutexLock lock(state_mutex_);
    return last_metrics_;
}

bool SearchEngine::wait_if_paused() {
    MutexLock lock(state_mutex_);
    while (state_ == EngineState::PAUSED) {
        state_cond_.wait(state_mutex_);
    }
    return state_ != EngineState::CANCELLED;
}

void SearchEngine::task_finished(bool was_cancelled) {
    if (in_flight_tasks_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        struct timespec end_wall{};
        struct rusage end_rusage{};
        clock_gettime(CLOCK_MONOTONIC, &end_wall);
        getrusage(RUSAGE_SELF, &end_rusage);

        MutexLock lock(state_mutex_);
        if (state_ != EngineState::CANCELLED) {
            state_ = was_cancelled ? EngineState::CANCELLED : EngineState::COMPLETED;
        }
        last_metrics_ = Metrics::compute(
            start_wall_, end_wall,
            start_rusage_, end_rusage,
            stats_, active_threads_);
        done_cond_.broadcast();
    }
}

void SearchEngine::process_directory(const std::string& dir_path, const SearchQuery& query) {
    bool ok = wait_if_paused();
    if (!ok || collector_.is_full()) {
        task_finished(!ok);
        return;
    }

    DIR* dir = opendir(dir_path.c_str());
    if (!dir) {
        stats_.errors_count.fetch_add(1, std::memory_order_relaxed);
        task_finished(false);
        return;
    }

    stats_.dirs_traversed.fetch_add(1, std::memory_order_relaxed);

    struct dirent* entry = nullptr;
    while ((entry = readdir(dir)) != nullptr) {
        if (!wait_if_paused()) {
            closedir(dir);
            task_finished(true);
            return;
        }
        if (collector_.is_full()) {
            break;
        }

        std::string name = entry->d_name;
        if (name == "." || name == "..") {
            continue;
        }
        if (!query.filter.include_hidden && FileFilter::is_hidden(name)) {
            continue;
        }

        std::string full_path = dir_path;
        if (!full_path.empty() && full_path.back() != '/') {
            full_path += '/';
        }
        full_path += name;

        struct stat st{};
        if (lstat(full_path.c_str(), &st) != 0) {
            stats_.errors_count.fetch_add(1, std::memory_order_relaxed);
            continue;
        }

        if (S_ISLNK(st.st_mode)) {
            continue; // Prevent symlink cycles
        }

        if (S_ISDIR(st.st_mode)) {
            in_flight_tasks_.fetch_add(1, std::memory_order_acq_rel);
            pool_->enqueue([this, full_path, query]() {
                process_directory(full_path, query);
            });
        } else if (S_ISREG(st.st_mode)) {
            process_file(full_path, name, st, query);
        }
    }

    closedir(dir);
    task_finished(false);
}

void SearchEngine::process_file(const std::string& file_path,
                                const std::string& file_name,
                                const struct stat& st,
                                const SearchQuery& query) {
    stats_.files_scanned.fetch_add(1, std::memory_order_relaxed);

    if (!FileFilter::matches_metadata(file_name, st, query.filter)) {
        stats_.files_skipped.fetch_add(1, std::memory_order_relaxed);
        return;
    }

    bool filename_matched = false;
    if (query.mode == SearchMode::FILENAME || query.mode == SearchMode::BOTH) {
        filename_matched = FileFilter::contains_pattern(
            file_name, query.pattern, query.case_sensitive);
    }

    std::vector<ContentMatch> content_matches;
    if ((query.mode == SearchMode::CONTENT || query.mode == SearchMode::BOTH) &&
        !query.pattern.empty()) {
        // Acquire semaphore permit before opening file descriptor
        SemaphoreGuard io_guard(io_semaphore_);

        std::ifstream ifs(file_path, std::ios::binary);
        if (!ifs.is_open()) {
            stats_.errors_count.fetch_add(1, std::memory_order_relaxed);
        } else {
            if (query.filter.skip_binary) {
                char probe[512];
                ifs.read(probe, sizeof(probe));
                std::streamsize n = ifs.gcount();
                if (n > 0 && FileFilter::is_likely_binary_buffer(probe, static_cast<size_t>(n))) {
                    stats_.files_skipped.fetch_add(1, std::memory_order_relaxed);
                    if (filename_matched) {
                        SearchResult res;
                        res.file_path = file_path;
                        res.file_name = file_name;
                        res.file_size = static_cast<uint64_t>(st.st_size);
                        res.mtime = st.st_mtime;
                        res.filename_matched = true;
                        if (collector_.add(std::move(res))) {
                            stats_.matches_found.fetch_add(1, std::memory_order_relaxed);
                        }
                    }
                    return;
                }
                ifs.clear();
                ifs.seekg(0, std::ios::beg);
            }

            std::string line;
            size_t line_no = 0;
            constexpr size_t MAX_MATCHES_PER_FILE = 25;

            while (std::getline(ifs, line)) {
                ++line_no;
                stats_.bytes_scanned.fetch_add(line.size() + 1, std::memory_order_relaxed);

                if ((line_no & 0x3FF) == 0) { // Check pause/cancel every 1024 lines
                    if (!wait_if_paused()) {
                        return;
                    }
                }

                if (FileFilter::contains_pattern(line, query.pattern, query.case_sensitive)) {
                    ContentMatch cm;
                    cm.line_number = line_no;
                    if (line.size() > 140) {
                        cm.line_preview = line.substr(0, 137) + "...";
                    } else {
                        cm.line_preview = line;
                    }
                    content_matches.push_back(std::move(cm));
                    if (content_matches.size() >= MAX_MATCHES_PER_FILE) {
                        break;
                    }
                }
            }
        }
    } else {
        stats_.bytes_scanned.fetch_add(static_cast<uint64_t>(st.st_size), std::memory_order_relaxed);
    }

    if (filename_matched || !content_matches.empty()) {
        SearchResult res;
        res.file_path = file_path;
        res.file_name = file_name;
        res.file_size = static_cast<uint64_t>(st.st_size);
        res.mtime = st.st_mtime;
        res.filename_matched = filename_matched;
        res.content_matches = std::move(content_matches);

        if (collector_.add(std::move(res))) {
            stats_.matches_found.fetch_add(1, std::memory_order_relaxed);
        }
    }
}

} // namespace os_search
