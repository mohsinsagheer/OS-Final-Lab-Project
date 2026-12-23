#ifndef OS_SEARCH_FILE_FILTER_HPP
#define OS_SEARCH_FILE_FILTER_HPP

#include "types.hpp"
#include <cstdint>
#include <ctime>
#include <string>
#include <sys/stat.h>

namespace os_search {

class FileFilter {
public:
    static bool matches_metadata(const std::string& filename,
                                 const struct stat& st,
                                 const SearchFilter& filter);

    static bool matches_entry(const FileEntry& entry, const SearchFilter& filter);

    static bool is_hidden(const std::string& name);
    static std::string get_extension(const std::string& filename);
    static std::string to_lower(const std::string& s);

    static bool contains_pattern(const std::string& text,
                                 const std::string& pattern,
                                 bool case_sensitive);

    static bool is_likely_binary_buffer(const char* data, size_t len);

    // Parsing helpers for CLI/TUI
    static int64_t parse_size(const std::string& str);   // e.g. "10K", "5M", "1G", "512"
    static time_t parse_date(const std::string& str);    // "YYYY-MM-DD"
    static std::string format_size(uint64_t bytes);
    static std::string format_time(time_t t);
};

} // namespace os_search

#endif // OS_SEARCH_FILE_FILTER_HPP
