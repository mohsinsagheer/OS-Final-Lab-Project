#include "file_filter.hpp"
#include "file_index.hpp"
#include "metrics.hpp"
#include "search_engine.hpp"
#include "terminal_ui.hpp"
#include "types.hpp"
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace os_search;

namespace {

void print_usage(const char* prog) {
    std::cout << "Usage: " << prog << " [OPTIONS]\n\n"
              << "If invoked with no options (or --tui), launches the interactive Terminal UI.\n\n"
              << "Options:\n"
              << "  -d, --dir <path>         Root directory to search (default: .)\n"
              << "  -q, --query <pattern>    Search pattern (substring)\n"
              << "  -m, --mode <mode>        Search mode: filename | content | both (default: both)\n"
              << "  -e, --ext <list>         Comma-separated extensions (e.g. .cpp,.h,.txt)\n"
              << "  --min-size <size>        Minimum file size (e.g. 512, 10K, 2M)\n"
              << "  --max-size <size>        Maximum file size (e.g. 5M, 1G)\n"
              << "  --after <YYYY-MM-DD>     Modified on or after date\n"
              << "  --before <YYYY-MM-DD>    Modified on or before date\n"
              << "  -t, --threads <N>        Worker thread pool size (default: 4)\n"
              << "  -c, --case-sensitive     Enable case-sensitive matching\n"
              << "  --hidden                 Include hidden files and directories\n"
              << "  --max-results <N>        Stop after N matching files\n"
              << "  --benchmark              Run single-thread vs multithread benchmark\n"
              << "  --bench-threads <list>   Thread counts for benchmark (default: 1,2,4,8)\n"
              << "  --index                  Build background index and query it\n"
              << "  --cli                    Force non-interactive CLI execution\n"
              << "  --tui                    Launch interactive Terminal UI\n"
              << "  -h, --help               Show this help message\n";
}

std::vector<std::string> split_csv(const std::string& s) {
    std::vector<std::string> out;
    std::stringstream ss(s);
    std::string item;
    while (std::getline(ss, item, ',')) {
        if (!item.empty()) out.push_back(item);
    }
    return out;
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc == 1) {
        TerminalUI ui;
        ui.run();
        return 0;
    }

    SearchQuery query;
    query.root_path = ".";
    query.mode = SearchMode::BOTH;
    query.num_threads = 4;

    bool force_tui = false;
    bool run_cli = false;
    bool run_bench = false;
    bool run_index = false;
    std::vector<size_t> bench_threads = {1, 2, 4, 8};

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        auto need_val = [&](const std::string& flag) -> std::string {
            if (i + 1 >= argc) {
                std::cerr << "Error: " << flag << " requires an argument.\n";
                std::exit(1);
            }
            return argv[++i];
        };

        if (arg == "-h" || arg == "--help") {
            print_usage(argv[0]);
            return 0;
        } else if (arg == "--tui") {
            force_tui = true;
        } else if (arg == "--cli") {
            run_cli = true;
        } else if (arg == "--benchmark") {
            run_bench = true;
            run_cli = true;
        } else if (arg == "--index") {
            run_index = true;
            run_cli = true;
        } else if (arg == "-d" || arg == "--dir") {
            query.root_path = need_val(arg);
            run_cli = true;
        } else if (arg == "-q" || arg == "--query") {
            query.pattern = need_val(arg);
            run_cli = true;
        } else if (arg == "-m" || arg == "--mode") {
            std::string m = FileFilter::to_lower(need_val(arg));
            if (m == "filename") query.mode = SearchMode::FILENAME;
            else if (m == "content") query.mode = SearchMode::CONTENT;
            else query.mode = SearchMode::BOTH;
            run_cli = true;
        } else if (arg == "-e" || arg == "--ext") {
            query.filter.extensions = split_csv(need_val(arg));
            run_cli = true;
        } else if (arg == "--min-size") {
            query.filter.min_size = FileFilter::parse_size(need_val(arg));
            run_cli = true;
        } else if (arg == "--max-size") {
            query.filter.max_size = FileFilter::parse_size(need_val(arg));
            run_cli = true;
        } else if (arg == "--after") {
            query.filter.modified_after = FileFilter::parse_date(need_val(arg));
            run_cli = true;
        } else if (arg == "--before") {
            query.filter.modified_before = FileFilter::parse_date(need_val(arg));
            run_cli = true;
        } else if (arg == "-t" || arg == "--threads") {
            query.num_threads = std::max<size_t>(1, std::stoul(need_val(arg)));
            run_cli = true;
        } else if (arg == "-c" || arg == "--case-sensitive") {
            query.case_sensitive = true;
            run_cli = true;
        } else if (arg == "--hidden") {
            query.filter.include_hidden = true;
            run_cli = true;
        } else if (arg == "--max-results") {
            query.max_results = std::stoul(need_val(arg));
            run_cli = true;
        } else if (arg == "--bench-threads") {
            bench_threads.clear();
            for (const auto& s : split_csv(need_val(arg))) {
                bench_threads.push_back(std::max<size_t>(1, std::stoul(s)));
            }
            run_cli = true;
        } else {
            std::cerr << "Unknown option: " << arg << "\n";
            print_usage(argv[0]);
            return 1;
        }
    }

    if (force_tui && !run_cli) {
        TerminalUI ui;
        ui.run();
        return 0;
    }

    TerminalUI::print_banner();

    if (run_bench) {
        std::cout << "Running benchmark on '" << query.root_path << "' (pattern: '"
                  << query.pattern << "', mode: " << mode_to_string(query.mode) << ")...\n";
        auto rows = Metrics::run_benchmark(query, bench_threads);
        TerminalUI::print_benchmark_table(rows);
        return 0;
    }

    if (run_index) {
        FileIndex idx;
        std::cout << "Starting background indexer on '" << query.root_path << "'...\n";
        idx.start_indexing(query.root_path, query.filter.include_hidden);
        idx.wait_until_ready();
        IndexStatus st = idx.status();
        std::cout << "Indexed " << st.total_files << " files across " << st.total_dirs
                  << " dirs in " << st.elapsed_ms << " ms.\n";
        auto entries = idx.query_entries(query);
        std::vector<SearchResult> results;
        results.reserve(entries.size());
        for (const auto& e : entries) {
            SearchResult r;
            r.file_path = e.path;
            r.file_name = e.name;
            r.file_size = e.size;
            r.mtime = e.mtime;
            r.filename_matched = true;
            results.push_back(std::move(r));
        }
        TerminalUI::print_results(results, query.pattern, 0, 50);
        return 0;
    }

    SearchEngine engine;
    PerformanceMetrics m = engine.run_search(query);
    auto results = engine.collector().get_results(SortOrder::PATH_ASC);
    TerminalUI::print_metrics(m);
    TerminalUI::print_results(results, query.pattern, 0, 50);
    return 0;
}
