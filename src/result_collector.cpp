#include "result_collector.hpp"
#include <algorithm>

namespace os_search {

ResultCollector::ResultCollector(size_t max_results)
    : max_results_(max_results) {}

void ResultCollector::set_max_results(size_t max_results) {
    MutexLock lock(mutex_);
    max_results_ = max_results;
}

void ResultCollector::set_on_match(MatchCallback cb) {
    MutexLock lock(mutex_);
    on_match_ = std::move(cb);
}

bool ResultCollector::add(SearchResult result) {
    MatchCallback cb_copy;
    SearchResult snapshot;
    {
        MutexLock lock(mutex_);
        if (max_results_ > 0 && results_.size() >= max_results_) {
            return false;
        }
        if (on_match_) {
            cb_copy = on_match_;
            snapshot = result;
        }
        results_.push_back(std::move(result));
    }
    if (cb_copy) {
        cb_copy(snapshot);
    }
    return true;
}

bool ResultCollector::is_full() const {
    MutexLock lock(mutex_);
    return max_results_ > 0 && results_.size() >= max_results_;
}

size_t ResultCollector::size() const {
    MutexLock lock(mutex_);
    return results_.size();
}

void ResultCollector::clear() {
    MutexLock lock(mutex_);
    results_.clear();
}

std::vector<SearchResult> ResultCollector::get_results(SortOrder order) const {
    std::vector<SearchResult> copy;
    {
        MutexLock lock(mutex_);
        copy = results_;
    }

    switch (order) {
        case SortOrder::PATH_ASC:
            std::sort(copy.begin(), copy.end(), [](const SearchResult& a, const SearchResult& b) {
                return a.file_path < b.file_path;
            });
            break;
        case SortOrder::SIZE_DESC:
            std::sort(copy.begin(), copy.end(), [](const SearchResult& a, const SearchResult& b) {
                if (a.file_size != b.file_size) return a.file_size > b.file_size;
                return a.file_path < b.file_path;
            });
            break;
        case SortOrder::MTIME_DESC:
            std::sort(copy.begin(), copy.end(), [](const SearchResult& a, const SearchResult& b) {
                if (a.mtime != b.mtime) return a.mtime > b.mtime;
                return a.file_path < b.file_path;
            });
            break;
        case SortOrder::NONE:
            break;
    }

    return copy;
}

} // namespace os_search
