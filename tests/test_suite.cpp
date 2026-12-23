#include "file_filter.hpp"
#include "file_index.hpp"
#include "metrics.hpp"
#include "result_collector.hpp"
#include "search_engine.hpp"
#include "sync_utils.hpp"
#include "thread_pool.hpp"
#include <atomic>
#include <cassert>
#include <iostream>
#include <string>
#include <unistd.h>
#include <vector>

using namespace os_search;

#define TEST_ASSERT(cond, msg)                                                 \
    do {                                                                       \
        if (!(cond)) {                                                         \
            std::cerr << "[FAIL] " << __func__ << ": " << (msg) << "\n";       \
            return false;                                                      \
        }                                                                      \
    } while (0)

bool test_thread_pool_race_free() {
    ThreadPool pool(8);
    Mutex mtx;
    int shared_counter = 0;
    constexpr int TOTAL_TASKS = 5000;

    for (int i = 0; i < TOTAL_TASKS; ++i) {
        pool.enqueue([&]() {
            MutexLock lock(mtx);
            ++shared_counter;
        });
    }
    pool.wait_all();

    TEST_ASSERT(shared_counter == TOTAL_TASKS,
                "Expected shared_counter == 5000, got " + std::to_string(shared_counter));
    return true;
}

bool test_semaphore_bounded_concurrency() {
    constexpr int PERMITS = 3;
    Semaphore sem(PERMITS);
    ThreadPool pool(8);
    std::atomic<int> active{0};
    std::atomic<int> max_observed{0};

    for (int i = 0; i < 40; ++i) {
        pool.enqueue([&]() {
            SemaphoreGuard guard(sem);
            int cur = active.fetch_add(1) + 1;
            int prev = max_observed.load();
            while (cur > prev && !max_observed.compare_exchange_weak(prev, cur)) {}
            usleep(2000);
            active.fetch_sub(1);
        });
    }
    pool.wait_all();

    TEST_ASSERT(max_observed.load() <= PERMITS && max_observed.load() >= 1,
                "Semaphore failed to bound concurrency");
    return true;
}

bool test_file_filters_and_parsing() {
    TEST_ASSERT(FileFilter::parse_size("512") == 512, "512 bytes");
    TEST_ASSERT(FileFilter::parse_size("2K") == 2048, "2K bytes");
    TEST_ASSERT(FileFilter::parse_size("1M") == 1048576, "1M bytes");
    TEST_ASSERT(FileFilter::parse_date("2025-01-15") > 0, "valid date");
    TEST_ASSERT(FileFilter::parse_date("invalid") == 0, "invalid date");

    const char bin_buf[] = {'E', 'L', 'F', '\0', '1'};
    TEST_ASSERT(FileFilter::is_likely_binary_buffer(bin_buf, sizeof(bin_buf)), "binary detected");

    const char txt_buf[] = {'H', 'e', 'l', 'l', 'o', '\n'};
    TEST_ASSERT(!FileFilter::is_likely_binary_buffer(txt_buf, sizeof(txt_buf)), "text detected");

    TEST_ASSERT(FileFilter::contains_pattern("MultithreadedEngine", "thread", false),
                "case-insensitive match");
    TEST_ASSERT(!FileFilter::contains_pattern("MultithreadedEngine", "THREAD", true),
                "case-sensitive mismatch");
    return true;
}

bool test_search_consistency_1_vs_4_threads() {
    SearchQuery q1;
    q1.root_path = "./sample_data";
    q1.pattern = "pthread";
    q1.mode = SearchMode::BOTH;
    q1.num_threads = 1;

    SearchEngine e1;
    e1.run_search(q1);
    auto r1 = e1.collector().get_results(SortOrder::PATH_ASC);

    SearchQuery q4 = q1;
    q4.num_threads = 4;
    SearchEngine e4;
    e4.run_search(q4);
    auto r4 = e4.collector().get_results(SortOrder::PATH_ASC);

    TEST_ASSERT(!r1.empty(), "Expected matches in sample_data");
    TEST_ASSERT(r1.size() == r4.size(), "1-thread and 4-thread result counts must match");
    for (size_t i = 0; i < r1.size(); ++i) {
        TEST_ASSERT(r1[i].file_path == r4[i].file_path, "Result paths must match identically");
    }
    return true;
}

bool test_extension_and_size_filters() {
    SearchQuery q;
    q.root_path = "./sample_data";
    q.pattern = "";
    q.mode = SearchMode::FILENAME;
    q.num_threads = 2;
    q.filter.extensions = {".cpp", ".h"};
    q.filter.min_size = 50;

    SearchEngine engine;
    engine.run_search(q);
    auto results = engine.collector().get_results(SortOrder::PATH_ASC);

    TEST_ASSERT(!results.empty(), "Expected .cpp/.h files >= 50B in sample_data");
    for (const auto& r : results) {
        std::string ext = FileFilter::get_extension(r.file_name);
        TEST_ASSERT(ext == ".cpp" || ext == ".h", "Unexpected extension: " + ext);
        TEST_ASSERT(r.file_size >= 50, "File smaller than min_size");
    }
    return true;
}

bool test_pause_resume_cancel() {
    SearchQuery q;
    q.root_path = "./sample_data";
    q.pattern = "thread";
    q.mode = SearchMode::BOTH;
    q.num_threads = 4;

    SearchEngine engine;
    engine.start_search(q);
    engine.pause();
    if (engine.state() == EngineState::PAUSED) {
        engine.resume();
    }
    engine.wait();
    TEST_ASSERT(engine.state() == EngineState::COMPLETED, "Expected COMPLETED after resume");

    // Test cancel
    SearchEngine engine2;
    engine2.start_search(q);
    engine2.cancel();
    engine2.wait();
    EngineState st = engine2.state();
    TEST_ASSERT(st == EngineState::CANCELLED || st == EngineState::COMPLETED,
                "Expected CANCELLED or fast COMPLETED");
    return true;
}

bool test_background_indexer() {
    FileIndex idx;
    TEST_ASSERT(idx.start_indexing("./sample_data", false), "Failed to start indexer");
    idx.wait_until_ready();
    IndexStatus st = idx.status();
    TEST_ASSERT(st.is_ready && st.total_files > 0, "Index should be ready with >0 files");

    SearchQuery q;
    q.pattern = "config";
    q.case_sensitive = false;
    auto entries = idx.query_entries(q);
    TEST_ASSERT(!entries.empty(), "Expected indexed match for 'config'");
    return true;
}

int main() {
    struct TestCase {
        const char* name;
        bool (*fn)();
    };

    TestCase cases[] = {
        {"ThreadPool Race-Free Mutex Counter", test_thread_pool_race_free},
        {"POSIX Semaphore Bounded Concurrency", test_semaphore_bounded_concurrency},
        {"FileFilter Parsing & Binary Detection", test_file_filters_and_parsing},
        {"Search Consistency (1 vs 4 Threads)", test_search_consistency_1_vs_4_threads},
        {"Extension & Size Metadata Filters", test_extension_and_size_filters},
        {"Pause / Resume / Cancel State Machine", test_pause_resume_cancel},
        {"Background Indexer (pthread + rwlock)", test_background_indexer},
    };

    int passed = 0;
    int total = sizeof(cases) / sizeof(cases[0]);

    std::cout << "Running " << total << " unit & concurrency tests...\n";
    for (const auto& tc : cases) {
        bool ok = tc.fn();
        std::cout << (ok ? "  [PASS] " : "  [FAIL] ") << tc.name << "\n";
        if (ok) ++passed;
    }

    std::cout << "\nSummary: " << passed << "/" << total << " tests passed.\n";
    return (passed == total) ? 0 : 1;
}
