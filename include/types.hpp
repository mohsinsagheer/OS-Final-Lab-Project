#ifndef OS_SEARCH_TYPES_HPP
#define OS_SEARCH_TYPES_HPP

#include <atomic>
#include <cstdint>
#include <ctime>
#include <string>
#include <vector>

namespace os_search {

enum class SearchMode {
    FILENAME,
    CONTENT,
    BOTH
};

enum class EngineState {
    IDLE,
    RUNNING,
    PAUSED,
    CANCELLED,
    COMPLETED
};

enum class SortOrder {
    NONE,
    PATH_ASC,
    SIZE_DESC,
    MTIME_DESC
};

struct SearchFilter {
    std::vector<std::string> extensions; // e.g., {".cpp", ".h"}
    int64_t min_size = -1;               // bytes, -1 = no limit
    int64_t max_size = -1;               // bytes, -1 = no limit
    time_t modified_after = 0;           // epoch seconds, 0 = no limit
    time_t modified_before = 0;          // epoch seconds, 0 = no limit
    bool include_hidden = false;         // include dotfiles/dotdirs
    bool skip_binary = true;             // skip binary files for content search
};

struct SearchQuery {
    std::string root_path = ".";
    std::string pattern;
    SearchMode mode = SearchMode::BOTH;
    bool case_sensitive = false;
    size_t num_threads = 4;
    size_t max_results = 0;              // 0 = unlimited
    SearchFilter filter;
};

struct FileEntry {
    std::string path;
    std::string name;
    std::string extension;
    uint64_t size = 0;
    time_t mtime = 0;
    bool is_directory = false;
};

struct ContentMatch {
    size_t line_number = 0;
    std::string line_preview;
};

struct SearchResult {
    std::string file_path;
    std::string file_name;
    uint64_t file_size = 0;
    time_t mtime = 0;
    bool filename_matched = false;
    std::vector<ContentMatch> content_matches;
};

struct SearchStats {
    std::atomic<uint64_t> files_scanned{0};
    std::atomic<uint64_t> dirs_traversed{0};
    std::atomic<uint64_t> bytes_scanned{0};
    std::atomic<uint64_t> matches_found{0};
    std::atomic<uint64_t> files_skipped{0};
    std::atomic<uint64_t> errors_count{0};

    void reset() {
        files_scanned.store(0, std::memory_order_relaxed);
        dirs_traversed.store(0, std::memory_order_relaxed);
        bytes_scanned.store(0, std::memory_order_relaxed);
        matches_found.store(0, std::memory_order_relaxed);
        files_skipped.store(0, std::memory_order_relaxed);
        errors_count.store(0, std::memory_order_relaxed);
    }
};

struct PerformanceMetrics {
    double wall_time_ms = 0.0;
    double user_cpu_ms = 0.0;
    double sys_cpu_ms = 0.0;
    double cpu_utilization_pct = 0.0;       // (user + sys) / wall * 100
    double normalized_cpu_pct = 0.0;        // cpu_utilization_pct / num_cores
    double files_per_sec = 0.0;
    double mb_per_sec = 0.0;
    uint64_t files_scanned = 0;
    uint64_t dirs_traversed = 0;
    uint64_t bytes_scanned = 0;
    uint64_t matches_found = 0;
    size_t threads_used = 1;
    long system_cores = 1;
};

struct BenchmarkRow {
    size_t threads = 1;
    PerformanceMetrics metrics;
    double speedup = 1.0;
    double efficiency_pct = 100.0;
};

inline std::string state_to_string(EngineState s) {
    switch (s) {
        case EngineState::IDLE:      return "IDLE";
        case EngineState::RUNNING:   return "RUNNING";
        case EngineState::PAUSED:    return "PAUSED";
        case EngineState::CANCELLED: return "CANCELLED";
        case EngineState::COMPLETED: return "COMPLETED";
    }
    return "UNKNOWN";
}

inline std::string mode_to_string(SearchMode m) {
    switch (m) {
        case SearchMode::FILENAME: return "Filename";
        case SearchMode::CONTENT:  return "Content";
        case SearchMode::BOTH:     return "Filename + Content";
    }
    return "Unknown";
}

} // namespace os_search

#endif // OS_SEARCH_TYPES_HPP
