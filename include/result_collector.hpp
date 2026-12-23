#ifndef OS_SEARCH_RESULT_COLLECTOR_HPP
#define OS_SEARCH_RESULT_COLLECTOR_HPP

#include "sync_utils.hpp"
#include "types.hpp"
#include <functional>
#include <vector>

namespace os_search {

/**
 * Thread-safe collector for SearchResult items produced by worker threads.
 * Uses a POSIX mutex to serialize insertions and snapshots without race conditions.
 */
class ResultCollector {
public:
    using MatchCallback = std::function<void(const SearchResult&)>;

    explicit ResultCollector(size_t max_results = 0);

    void set_max_results(size_t max_results);
    void set_on_match(MatchCallback cb);

    // Returns true if added, false if max_results cap was already reached.
    bool add(SearchResult result);

    bool is_full() const;
    size_t size() const;
    void clear();

    std::vector<SearchResult> get_results(SortOrder order = SortOrder::PATH_ASC) const;

private:
    mutable Mutex mutex_;
    std::vector<SearchResult> results_;
    size_t max_results_ = 0;
    MatchCallback on_match_;
};

} // namespace os_search

#endif // OS_SEARCH_RESULT_COLLECTOR_HPP
