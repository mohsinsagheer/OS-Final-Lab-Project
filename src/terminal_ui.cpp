#include "terminal_ui.hpp"
#include "file_filter.hpp"
#include "metrics.hpp"
#include <algorithm>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>

namespace os_search {

namespace ansi {
constexpr const char* RESET   = "\033[0m";
constexpr const char* BOLD    = "\033[1m";
constexpr const char* DIM     = "\033[2m";
constexpr const char* RED     = "\033[31m";
constexpr const char* GREEN   = "\033[32m";
constexpr const char* YELLOW  = "\033[33m";
constexpr const char* BLUE    = "\033[34m";
constexpr const char* MAGENTA = "\033[35m";
constexpr const char* CYAN    = "\033[36m";
constexpr const char* WHITE   = "\033[37m";
} // namespace ansi

namespace {

class RawTerminalGuard {
public:
    RawTerminalGuard() {
        if (isatty(STDIN_FILENO)) {
            tcgetattr(STDIN_FILENO, &orig_);
            struct termios raw = orig_;
            raw.c_lflag &= ~(ICANON | ECHO);
            raw.c_cc[VMIN] = 0;
            raw.c_cc[VTIME] = 0;
            tcsetattr(STDIN_FILENO, TCSANOW, &raw);
            active_ = true;
        }
    }
    ~RawTerminalGuard() {
        if (active_) {
            tcsetattr(STDIN_FILENO, TCSANOW, &orig_);
        }
    }
    RawTerminalGuard(const RawTerminalGuard&) = delete;
    RawTerminalGuard& operator=(const RawTerminalGuard&) = delete;

    char poll_char(int timeout_ms) {
        if (!active_) {
            usleep(static_cast<useconds_t>(timeout_ms) * 1000);
            return 0;
        }
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(STDIN_FILENO, &rfds);
        struct timeval tv{};
        tv.tv_sec = timeout_ms / 1000;
        tv.tv_usec = (timeout_ms % 1000) * 1000;
        int ret = select(STDIN_FILENO + 1, &rfds, nullptr, nullptr, &tv);
        if (ret > 0 && FD_ISSET(STDIN_FILENO, &rfds)) {
            char c = 0;
            if (read(STDIN_FILENO, &c, 1) == 1) {
                return c;
            }
        }
        return 0;
    }

private:
    struct termios orig_{};
    bool active_ = false;
};

std::string highlight_match(const std::string& text,
                            const std::string& pattern,
                            bool case_sensitive) {
    if (pattern.empty()) return text;
    std::string lower_text = case_sensitive ? text : FileFilter::to_lower(text);
    std::string lower_pat = case_sensitive ? pattern : FileFilter::to_lower(pattern);
    size_t pos = lower_text.find(lower_pat);
    if (pos == std::string::npos) return text;

    std::string out;
    out += text.substr(0, pos);
    out += ansi::BOLD;
    out += ansi::YELLOW;
    out += text.substr(pos, pattern.size());
    out += ansi::RESET;
    out += text.substr(pos + pattern.size());
    return out;
}

} // namespace

TerminalUI::TerminalUI() {
    query_.root_path = ".";
    query_.pattern = "";
    query_.mode = SearchMode::BOTH;
    query_.case_sensitive = false;
    query_.num_threads = static_cast<size_t>(std::max(1L, Metrics::get_online_cores()));
}

TerminalUI::~TerminalUI() {
    index_.stop_indexing();
    engine_.cancel();
    engine_.wait();
}

void TerminalUI::clear_screen() {
    std::cout << "\033[2J\033[H" << std::flush;
}

void TerminalUI::pause_prompt() {
    std::cout << "\n" << ansi::DIM << "Press Enter to continue..." << ansi::RESET;
    std::string dummy;
    std::getline(std::cin, dummy);
}

std::string TerminalUI::read_line(const std::string& prompt, const std::string& default_val) {
    std::cout << ansi::CYAN << prompt << ansi::RESET;
    if (!default_val.empty()) {
        std::cout << " [" << ansi::DIM << default_val << ansi::RESET << "]";
    }
    std::cout << ": ";
    std::string input;
    std::getline(std::cin, input);
    if (input.empty()) return default_val;
    return input;
}

void TerminalUI::print_banner() {
    std::cout << ansi::BOLD << ansi::CYAN
              << "┌──────────────────────────────────────────────────────────────────────┐\n"
              << "│          MULTITHREADED FILE SEARCH ENGINE (POSIX / pthreads)         │\n"
              << "│   Recursive Parallel Search • Background Indexer • Benchmark Suite   │\n"
              << "└──────────────────────────────────────────────────────────────────────┘"
              << ansi::RESET << "\n";
}

void TerminalUI::print_metrics(const PerformanceMetrics& m) {
    std::cout << "\n" << ansi::BOLD << ansi::BLUE
              << "┌─ Search Statistics & CPU Utilization ────────────────────────────────┐\n"
              << ansi::RESET;
    std::cout << std::fixed << std::setprecision(2);
    std::cout << "  Threads Used      : " << ansi::BOLD << m.threads_used << ansi::RESET
              << " (Online CPU Cores: " << m.system_cores << ")\n";
    std::cout << "  Wall-Clock Time   : " << ansi::GREEN << m.wall_time_ms << " ms" << ansi::RESET << "\n";
    std::cout << "  User CPU Time     : " << m.user_cpu_ms << " ms\n";
    std::cout << "  System CPU Time   : " << m.sys_cpu_ms << " ms\n";
    std::cout << "  CPU Utilization   : " << ansi::YELLOW << m.cpu_utilization_pct << "%"
              << ansi::RESET << " (Normalized per core: " << m.normalized_cpu_pct << "%)\n";
    std::cout << "  Files Scanned     : " << m.files_scanned
              << "  |  Dirs Traversed: " << m.dirs_traversed << "\n";
    std::cout << "  Data Scanned      : " << FileFilter::format_size(m.bytes_scanned)
              << "  |  Matches Found : " << ansi::BOLD << ansi::GREEN << m.matches_found
              << ansi::RESET << "\n";
    std::cout << "  Throughput        : " << m.files_per_sec << " files/sec  |  "
              << m.mb_per_sec << " MB/sec\n";
    std::cout << ansi::BOLD << ansi::BLUE
              << "└──────────────────────────────────────────────────────────────────────┘"
              << ansi::RESET << "\n";
}

void TerminalUI::print_results(const std::vector<SearchResult>& results,
                               const std::string& pattern,
                               size_t offset,
                               size_t limit) {
    if (results.empty()) {
        std::cout << ansi::YELLOW << "  No matching files found.\n" << ansi::RESET;
        return;
    }

    size_t end = std::min(results.size(), offset + limit);
    std::cout << "\n" << ansi::BOLD << "Showing results " << (offset + 1) << "-" << end
              << " of " << results.size() << ":" << ansi::RESET << "\n";
    std::cout << std::string(72, '-') << "\n";

    for (size_t i = offset; i < end; ++i) {
        const auto& r = results[i];
        std::cout << ansi::BOLD << "[" << (i + 1) << "] " << ansi::GREEN << r.file_path
                  << ansi::RESET << " " << ansi::DIM << "("
                  << FileFilter::format_size(r.file_size) << ", "
                  << FileFilter::format_time(r.mtime) << ")" << ansi::RESET;
        if (r.filename_matched) {
            std::cout << " " << ansi::CYAN << "[FILENAME MATCH]" << ansi::RESET;
        }
        std::cout << "\n";

        size_t shown = 0;
        for (const auto& cm : r.content_matches) {
            std::cout << "    " << ansi::MAGENTA << "L" << cm.line_number << ": "
                      << ansi::RESET << highlight_match(cm.line_preview, pattern, false) << "\n";
            if (++shown >= 5 && r.content_matches.size() > 5) {
                std::cout << "    " << ansi::DIM << "... ("
                          << (r.content_matches.size() - 5) << " more matches in file)"
                          << ansi::RESET << "\n";
                break;
            }
        }
    }
    std::cout << std::string(72, '-') << "\n";
}

void TerminalUI::print_benchmark_table(const std::vector<BenchmarkRow>& rows) {
    std::cout << "\n" << ansi::BOLD << ansi::CYAN
              << "┌─────────┬────────────┬─────────┬────────────┬───────────┬────────────┬─────────┐\n"
              << "│ Threads │ Wall (ms)  │ Speedup │ Efficiency │ CPU Util% │ Files/sec  │ Matches │\n"
              << "├─────────┼────────────┼─────────┼────────────┼───────────┼────────────┼─────────┤\n"
              << ansi::RESET;

    for (const auto& row : rows) {
        std::cout << "│ " << std::setw(7) << row.threads
                  << " │ " << std::setw(10) << std::fixed << std::setprecision(2) << row.metrics.wall_time_ms
                  << " │ " << std::setw(6) << std::setprecision(2) << row.speedup << "x"
                  << " │ " << std::setw(9) << std::setprecision(1) << row.efficiency_pct << "%"
                  << " │ " << std::setw(8) << std::setprecision(1) << row.metrics.cpu_utilization_pct << "%"
                  << " │ " << std::setw(10) << std::setprecision(1) << row.metrics.files_per_sec
                  << " │ " << std::setw(7) << row.metrics.matches_found
                  << " │\n";
    }
    std::cout << ansi::BOLD << ansi::CYAN
              << "└─────────┴────────────┴─────────┴────────────┴───────────┴────────────┴─────────┘"
              << ansi::RESET << "\n";
}

void TerminalUI::run() {
    while (true) {
        clear_screen();
        print_banner();

        IndexStatus ist = index_.status();
        std::cout << ansi::BOLD << "Current Configuration:" << ansi::RESET << "\n"
                  << "  Root Dir : " << ansi::WHITE << query_.root_path << ansi::RESET
                  << "   |  Pattern : " << ansi::YELLOW
                  << (query_.pattern.empty() ? "<ALL FILES>" : query_.pattern) << ansi::RESET << "\n"
                  << "  Mode     : " << mode_to_string(query_.mode)
                  << "   |  Threads : " << query_.num_threads
                  << "   |  Case-Sensitive: " << (query_.case_sensitive ? "Yes" : "No") << "\n";

        if (!query_.filter.extensions.empty() || query_.filter.min_size >= 0 ||
            query_.filter.max_size >= 0 || query_.filter.modified_after > 0 ||
            query_.filter.modified_before > 0) {
            std::cout << "  Filters  : ";
            if (!query_.filter.extensions.empty()) {
                std::cout << "ext=[";
                for (size_t i = 0; i < query_.filter.extensions.size(); ++i) {
                    if (i > 0) std::cout << ",";
                    std::cout << query_.filter.extensions[i];
                }
                std::cout << "] ";
            }
            if (query_.filter.min_size >= 0) {
                std::cout << "min=" << FileFilter::format_size(static_cast<uint64_t>(query_.filter.min_size)) << " ";
            }
            if (query_.filter.max_size >= 0) {
                std::cout << "max=" << FileFilter::format_size(static_cast<uint64_t>(query_.filter.max_size)) << " ";
            }
            if (query_.filter.modified_after > 0) {
                std::cout << "after=" << FileFilter::format_time(query_.filter.modified_after) << " ";
            }
            if (query_.filter.modified_before > 0) {
                std::cout << "before=" << FileFilter::format_time(query_.filter.modified_before) << " ";
            }
            std::cout << "\n";
        }

        std::cout << "  Index    : ";
        if (ist.is_indexing) {
            std::cout << ansi::YELLOW << "INDEXING (" << ist.total_files << " files)" << ansi::RESET << "\n";
        } else if (ist.is_ready) {
            std::cout << ansi::GREEN << "READY (" << ist.total_files << " files in "
                      << ist.root_path << ")" << ansi::RESET << "\n";
        } else {
            std::cout << ansi::DIM << "Not Built" << ansi::RESET << "\n";
        }

        std::cout << "\n" << ansi::BOLD << "Main Menu:" << ansi::RESET << "\n"
                  << "  [1] Configure Search Query & Filters\n"
                  << "  [2] Run Live Multithreaded Search (with Pause/Resume/Cancel)\n"
                  << "  [3] Background Indexer & Instant Indexed Search\n"
                  << "  [4] Single-Thread vs Multithread Benchmark\n"
                  << "  [5] Browse Last Search Results (" << last_results_.size() << " matches)\n"
                  << "  [0] Exit\n\n";

        std::string choice = read_line("Select option", "2");
        if (choice == "1") {
            menu_configure_search();
        } else if (choice == "2") {
            menu_run_live_search();
        } else if (choice == "3") {
            menu_background_indexer();
        } else if (choice == "4") {
            menu_run_benchmark();
        } else if (choice == "5") {
            menu_browse_results();
        } else if (choice == "0" || choice == "q" || choice == "Q") {
            break;
        }
    }
}

void TerminalUI::menu_configure_search() {
    clear_screen();
    print_banner();
    std::cout << ansi::BOLD << "Configure Search Parameters\n\n" << ansi::RESET;

    query_.root_path = read_line("Root directory", query_.root_path);
    query_.pattern = read_line("Search pattern (empty = match all)", query_.pattern);

    std::string mode_in = read_line("Mode (1=Filename, 2=Content, 3=Both)", "3");
    if (mode_in == "1") query_.mode = SearchMode::FILENAME;
    else if (mode_in == "2") query_.mode = SearchMode::CONTENT;
    else query_.mode = SearchMode::BOTH;

    std::string cs = read_line("Case sensitive? (y/n)", query_.case_sensitive ? "y" : "n");
    query_.case_sensitive = (!cs.empty() && (cs[0] == 'y' || cs[0] == 'Y'));

    std::string threads_in = read_line("Thread pool size", std::to_string(query_.num_threads));
    try {
        size_t t = std::stoul(threads_in);
        if (t > 0 && t <= 128) query_.num_threads = t;
    } catch (...) {}

    std::string ext_in = read_line("Extensions filter (comma-separated, e.g. .cpp,.h or 'clear')", "");
    if (ext_in == "clear") {
        query_.filter.extensions.clear();
    } else if (!ext_in.empty()) {
        query_.filter.extensions.clear();
        std::stringstream ss(ext_in);
        std::string item;
        while (std::getline(ss, item, ',')) {
            if (!item.empty()) query_.filter.extensions.push_back(item);
        }
    }

    std::string min_in = read_line("Min file size (e.g. 100B, 1K, 2M or 'clear')", "");
    if (min_in == "clear") query_.filter.min_size = -1;
    else if (!min_in.empty()) query_.filter.min_size = FileFilter::parse_size(min_in);

    std::string max_in = read_line("Max file size (e.g. 10M, 1G or 'clear')", "");
    if (max_in == "clear") query_.filter.max_size = -1;
    else if (!max_in.empty()) query_.filter.max_size = FileFilter::parse_size(max_in);

    std::string after_in = read_line("Modified after (YYYY-MM-DD or 'clear')", "");
    if (after_in == "clear") query_.filter.modified_after = 0;
    else if (!after_in.empty()) query_.filter.modified_after = FileFilter::parse_date(after_in);

    std::string before_in = read_line("Modified before (YYYY-MM-DD or 'clear')", "");
    if (before_in == "clear") query_.filter.modified_before = 0;
    else if (!before_in.empty()) query_.filter.modified_before = FileFilter::parse_date(before_in);

    std::cout << ansi::GREEN << "\nConfiguration updated!" << ansi::RESET << "\n";
    pause_prompt();
}

void TerminalUI::menu_run_live_search() {
    clear_screen();
    print_banner();
    std::cout << ansi::BOLD << "Live Multithreaded Search\n" << ansi::RESET
              << "Controls during search: "
              << ansi::YELLOW << "[P] Pause" << ansi::RESET << "  "
              << ansi::GREEN  << "[R] Resume" << ansi::RESET << "  "
              << ansi::RED    << "[C] Cancel" << ansi::RESET << "\n\n";

    engine_.start_search(query_);

    {
        RawTerminalGuard raw_tty;
        int tick = 0;
        const char spinner[] = {'|', '/', '-', '\\'};

        while (true) {
            EngineState st = engine_.state();
            uint64_t files = engine_.stats().files_scanned.load(std::memory_order_relaxed);
            uint64_t dirs = engine_.stats().dirs_traversed.load(std::memory_order_relaxed);
            uint64_t matches = engine_.stats().matches_found.load(std::memory_order_relaxed);
            uint64_t bytes = engine_.stats().bytes_scanned.load(std::memory_order_relaxed);

            std::string badge;
            if (st == EngineState::RUNNING) badge = std::string(ansi::GREEN) + "[RUNNING]" + ansi::RESET;
            else if (st == EngineState::PAUSED) badge = std::string(ansi::YELLOW) + "[PAUSED ]" + ansi::RESET;
            else if (st == EngineState::CANCELLED) badge = std::string(ansi::RED) + "[CANCELLED]" + ansi::RESET;
            else badge = std::string(ansi::CYAN) + "[COMPLETED]" + ansi::RESET;

            std::cout << "\r  " << spinner[tick % 4] << " " << badge
                      << " Files: " << files
                      << " | Dirs: " << dirs
                      << " | Data: " << FileFilter::format_size(bytes)
                      << " | Matches: " << ansi::BOLD << matches << ansi::RESET
                      << "   " << std::flush;

            if (st == EngineState::COMPLETED || st == EngineState::CANCELLED) {
                break;
            }

            char ch = raw_tty.poll_char(60);
            if (ch == 'p' || ch == 'P') {
                engine_.pause();
            } else if (ch == 'r' || ch == 'R') {
                engine_.resume();
            } else if (ch == 'c' || ch == 'C') {
                engine_.cancel();
            }
            ++tick;
        }
    }

    engine_.wait();
    std::cout << "\n";

    last_metrics_ = engine_.last_metrics();
    has_metrics_ = true;
    last_results_ = engine_.collector().get_results(SortOrder::PATH_ASC);

    print_metrics(last_metrics_);
    print_results(last_results_, query_.pattern, 0, 10);
    pause_prompt();
}

void TerminalUI::menu_background_indexer() {
    while (true) {
        clear_screen();
        print_banner();
        IndexStatus st = index_.status();

        std::cout << ansi::BOLD << "Background File Indexer (pthread + pthread_rwlock_t)\n\n" << ansi::RESET;
        std::cout << "  Status      : "
                  << (st.is_indexing ? (std::string(ansi::YELLOW) + "INDEXING")
                      : (st.is_ready ? (std::string(ansi::GREEN) + "READY")
                                     : (std::string(ansi::DIM) + "IDLE")))
                  << ansi::RESET << "\n";
        std::cout << "  Root Path   : " << (st.root_path.empty() ? "<none>" : st.root_path) << "\n";
        std::cout << "  Files Index : " << st.total_files << " files across " << st.total_dirs << " dirs\n";
        std::cout << "  Index Time  : " << std::fixed << std::setprecision(2) << st.elapsed_ms << " ms\n\n";

        std::cout << "  [1] Start Background Indexing (" << query_.root_path << ")\n"
                  << "  [2] Stop Indexing\n"
                  << "  [3] Refresh Status\n"
                  << "  [4] Instant Indexed Search (Filename + Metadata Filters)\n"
                  << "  [0] Back to Main Menu\n\n";

        std::string ch = read_line("Select option", "4");
        if (ch == "1") {
            std::string root = read_line("Directory to index", query_.root_path);
            index_.start_indexing(root, query_.filter.include_hidden);
            std::cout << ansi::GREEN << "Background indexer thread started!\n" << ansi::RESET;
            pause_prompt();
        } else if (ch == "2") {
            index_.stop_indexing();
            std::cout << ansi::YELLOW << "Background indexer stopped.\n" << ansi::RESET;
            pause_prompt();
        } else if (ch == "3") {
            continue;
        } else if (ch == "4") {
            struct timespec t0{}, t1{};
            clock_gettime(CLOCK_MONOTONIC, &t0);
            auto entries = index_.query_entries(query_);
            clock_gettime(CLOCK_MONOTONIC, &t1);
            double ms = (static_cast<double>(t1.tv_sec - t0.tv_sec) * 1000.0) +
                        (static_cast<double>(t1.tv_nsec - t0.tv_nsec) / 1000000.0);

            std::vector<SearchResult> res;
            res.reserve(entries.size());
            for (const auto& e : entries) {
                SearchResult r;
                r.file_path = e.path;
                r.file_name = e.name;
                r.file_size = e.size;
                r.mtime = e.mtime;
                r.filename_matched = true;
                res.push_back(std::move(r));
            }
            last_results_ = std::move(res);
            std::cout << ansi::GREEN << "\nIndexed query completed in "
                      << std::fixed << std::setprecision(3) << ms << " ms ("
                      << last_results_.size() << " matches)\n" << ansi::RESET;
            print_results(last_results_, query_.pattern, 0, 15);
            pause_prompt();
        } else if (ch == "0" || ch == "q") {
            break;
        }
    }
}

void TerminalUI::menu_run_benchmark() {
    clear_screen();
    print_banner();
    std::cout << ansi::BOLD << "Single-Thread vs Multithread Benchmark\n\n" << ansi::RESET;
    std::cout << "  Root Dir : " << query_.root_path << "\n"
              << "  Pattern  : " << (query_.pattern.empty() ? "<ALL FILES>" : query_.pattern) << "\n"
              << "  Mode     : " << mode_to_string(query_.mode) << "\n\n";

    std::string threads_str = read_line("Thread counts to benchmark (comma-separated)", "1,2,4,8");
    std::vector<size_t> counts;
    std::stringstream ss(threads_str);
    std::string item;
    while (std::getline(ss, item, ',')) {
        try {
            size_t t = std::stoul(item);
            if (t > 0 && t <= 64) counts.push_back(t);
        } catch (...) {}
    }
    if (counts.empty()) counts = {1, 2, 4, 8};

    std::cout << ansi::YELLOW << "\nRunning benchmark across " << counts.size()
              << " thread configurations...\n" << ansi::RESET;

    auto rows = Metrics::run_benchmark(query_, counts);
    print_benchmark_table(rows);
    pause_prompt();
}

void TerminalUI::menu_browse_results() {
    if (last_results_.empty()) {
        clear_screen();
        print_banner();
        std::cout << ansi::YELLOW << "No results in memory. Run a search first.\n" << ansi::RESET;
        pause_prompt();
        return;
    }

    size_t offset = 0;
    const size_t page_size = 15;
    while (true) {
        clear_screen();
        print_banner();
        if (has_metrics_) {
            print_metrics(last_metrics_);
        }
        print_results(last_results_, query_.pattern, offset, page_size);
        std::cout << "  [N] Next Page  [P] Prev Page  [1] Sort Path  [2] Sort Size  [3] Sort Date  [0] Back\n";
        std::string cmd = read_line("Action", "0");
        if (cmd == "n" || cmd == "N") {
            if (offset + page_size < last_results_.size()) offset += page_size;
        } else if (cmd == "p" || cmd == "P") {
            offset = (offset >= page_size) ? (offset - page_size) : 0;
        } else if (cmd == "1") {
            std::sort(last_results_.begin(), last_results_.end(),
                      [](const SearchResult& a, const SearchResult& b) { return a.file_path < b.file_path; });
            offset = 0;
        } else if (cmd == "2") {
            std::sort(last_results_.begin(), last_results_.end(),
                      [](const SearchResult& a, const SearchResult& b) { return a.file_size > b.file_size; });
            offset = 0;
        } else if (cmd == "3") {
            std::sort(last_results_.begin(), last_results_.end(),
                      [](const SearchResult& a, const SearchResult& b) { return a.mtime > b.mtime; });
            offset = 0;
        } else if (cmd == "0" || cmd == "q" || cmd == "Q") {
            break;
        }
    }
}

} // namespace os_search
