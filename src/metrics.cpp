#include "metrics.hpp"
#include "search_engine.hpp"
#include <algorithm>
#include <unistd.h>

namespace os_search {

namespace {
double timeval_to_ms(const struct timeval& tv) {
    return static_cast<double>(tv.tv_sec) * 1000.0 +
           static_cast<double>(tv.tv_usec) / 1000.0;
}
} // namespace

long Metrics::get_online_cores() {
    long cores = sysconf(_SC_NPROCESSORS_ONLN);
    return cores > 0 ? cores : 1;
}

PerformanceMetrics Metrics::compute(const struct timespec& start_wall,
                                    const struct timespec& end_wall,
                                    const struct rusage& start_rusage,
                                    const struct rusage& end_rusage,
                                    const SearchStats& stats,
                                    size_t threads_used) {
    PerformanceMetrics m;
    double wall_ms = (static_cast<double>(end_wall.tv_sec - start_wall.tv_sec) * 1000.0) +
                     (static_cast<double>(end_wall.tv_nsec - start_wall.tv_nsec) / 1000000.0);
    if (wall_ms < 0.001) wall_ms = 0.001;

    double user_ms = timeval_to_ms(end_rusage.ru_utime) - timeval_to_ms(start_rusage.ru_utime);
    double sys_ms = timeval_to_ms(end_rusage.ru_stime) - timeval_to_ms(start_rusage.ru_stime);
    if (user_ms < 0.0) user_ms = 0.0;
    if (sys_ms < 0.0) sys_ms = 0.0;

    long cores = get_online_cores();

    m.wall_time_ms = wall_ms;
    m.user_cpu_ms = user_ms;
    m.sys_cpu_ms = sys_ms;
    m.cpu_utilization_pct = ((user_ms + sys_ms) / wall_ms) * 100.0;
    m.normalized_cpu_pct = m.cpu_utilization_pct / static_cast<double>(cores);

    m.files_scanned = stats.files_scanned.load(std::memory_order_relaxed);
    m.dirs_traversed = stats.dirs_traversed.load(std::memory_order_relaxed);
    m.bytes_scanned = stats.bytes_scanned.load(std::memory_order_relaxed);
    m.matches_found = stats.matches_found.load(std::memory_order_relaxed);
    m.threads_used = threads_used;
    m.system_cores = cores;

    double wall_sec = wall_ms / 1000.0;
    m.files_per_sec = static_cast<double>(m.files_scanned) / wall_sec;
    m.mb_per_sec = (static_cast<double>(m.bytes_scanned) / (1024.0 * 1024.0)) / wall_sec;

    return m;
}

std::vector<BenchmarkRow> Metrics::run_benchmark(
    const SearchQuery& base_query,
    const std::vector<size_t>& thread_counts) {

    std::vector<size_t> counts = thread_counts;
    if (counts.empty()) {
        counts = {1, 2, 4, 8};
    }
    if (std::find(counts.begin(), counts.end(), 1) == counts.end()) {
        counts.insert(counts.begin(), 1);
    }

    std::vector<BenchmarkRow> rows;
    double baseline_wall_ms = 0.0;

    for (size_t t : counts) {
        SearchQuery q = base_query;
        q.num_threads = t;

        SearchEngine engine;
        PerformanceMetrics m = engine.run_search(q);

        if (t == 1 || baseline_wall_ms <= 0.0) {
            if (t == 1) {
                baseline_wall_ms = m.wall_time_ms;
            }
        }

        BenchmarkRow row;
        row.threads = t;
        row.metrics = m;
        if (baseline_wall_ms > 0.0) {
            row.speedup = baseline_wall_ms / m.wall_time_ms;
            row.efficiency_pct = (row.speedup / static_cast<double>(t)) * 100.0;
        }
        rows.push_back(row);
    }

    return rows;
}

} // namespace os_search
