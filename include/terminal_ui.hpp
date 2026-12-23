#ifndef OS_SEARCH_TERMINAL_UI_HPP
#define OS_SEARCH_TERMINAL_UI_HPP

#include "file_index.hpp"
#include "search_engine.hpp"
#include "types.hpp"
#include <string>
#include <vector>

namespace os_search {

class TerminalUI {
public:
    TerminalUI();
    ~TerminalUI();

    void run();

    // Reusable CLI/TUI formatting helpers
    static void print_banner();
    static void print_metrics(const PerformanceMetrics& m);
    static void print_results(const std::vector<SearchResult>& results,
                              const std::string& pattern,
                              size_t offset = 0,
                              size_t limit = 20);
    static void print_benchmark_table(const std::vector<BenchmarkRow>& rows);

private:
    void clear_screen();
    void pause_prompt();
    std::string read_line(const std::string& prompt, const std::string& default_val = "");

    void menu_configure_search();
    void menu_run_live_search();
    void menu_background_indexer();
    void menu_run_benchmark();
    void menu_browse_results();

    SearchQuery query_;
    SearchEngine engine_;
    FileIndex index_;
    std::vector<SearchResult> last_results_;
    PerformanceMetrics last_metrics_;
    bool has_metrics_ = false;
};

} // namespace os_search

#endif // OS_SEARCH_TERMINAL_UI_HPP
