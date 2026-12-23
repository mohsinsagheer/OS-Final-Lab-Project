#ifndef OS_SEARCH_METRICS_HPP
#define OS_SEARCH_METRICS_HPP

#include "types.hpp"
#include <ctime>
#include <sys/resource.h>
#include <vector>

namespace os_search {

class Metrics {
public:
    static PerformanceMetrics compute(const struct timespec& start_wall,
                                      const struct timespec& end_wall,
                                      const struct rusage& start_rusage,
                                      const struct rusage& end_rusage,
                                      const SearchStats& stats,
                                      size_t threads_used);

    static long get_online_cores();

    static std::vector<BenchmarkRow> run_benchmark(
        const SearchQuery& base_query,
        const std::vector<size_t>& thread_counts = {1, 2, 4, 8});
};

} // namespace os_search

#endif // OS_SEARCH_METRICS_HPP
