#include "file_filter.hpp"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <sstream>

namespace os_search {

std::string FileFilter::to_lower(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

bool FileFilter::is_hidden(const std::string& name) {
    return !name.empty() && name[0] == '.' && name != "." && name != "..";
}

std::string FileFilter::get_extension(const std::string& filename) {
    size_t dot = filename.rfind('.');
    if (dot == std::string::npos || dot == 0 || dot == filename.size() - 1) {
        return "";
    }
    return to_lower(filename.substr(dot));
}

bool FileFilter::matches_metadata(const std::string& filename,
                                  const struct stat& st,
                                  const SearchFilter& filter) {
    if (!filter.include_hidden && is_hidden(filename)) {
        return false;
    }

    if (!filter.extensions.empty()) {
        std::string ext = get_extension(filename);
        bool ext_ok = false;
        for (const auto& allowed : filter.extensions) {
            std::string norm = to_lower(allowed);
            if (!norm.empty() && norm[0] != '.') {
                norm = "." + norm;
            }
            if (ext == norm) {
                ext_ok = true;
                break;
            }
        }
        if (!ext_ok) {
            return false;
        }
    }

    int64_t fsize = static_cast<int64_t>(st.st_size);
    if (filter.min_size >= 0 && fsize < filter.min_size) {
        return false;
    }
    if (filter.max_size >= 0 && fsize > filter.max_size) {
        return false;
    }

    if (filter.modified_after > 0 && st.st_mtime < filter.modified_after) {
        return false;
    }
    if (filter.modified_before > 0 && st.st_mtime > filter.modified_before) {
        return false;
    }

    return true;
}

bool FileFilter::matches_entry(const FileEntry& entry, const SearchFilter& filter) {
    if (entry.is_directory) {
        return false;
    }
    if (!filter.include_hidden && is_hidden(entry.name)) {
        return false;
    }
    if (!filter.extensions.empty()) {
        std::string ext = to_lower(entry.extension);
        bool ext_ok = false;
        for (const auto& allowed : filter.extensions) {
            std::string norm = to_lower(allowed);
            if (!norm.empty() && norm[0] != '.') {
                norm = "." + norm;
            }
            if (ext == norm) {
                ext_ok = true;
                break;
            }
        }
        if (!ext_ok) {
            return false;
        }
    }
    int64_t fsize = static_cast<int64_t>(entry.size);
    if (filter.min_size >= 0 && fsize < filter.min_size) {
        return false;
    }
    if (filter.max_size >= 0 && fsize > filter.max_size) {
        return false;
    }
    if (filter.modified_after > 0 && entry.mtime < filter.modified_after) {
        return false;
    }
    if (filter.modified_before > 0 && entry.mtime > filter.modified_before) {
        return false;
    }
    return true;
}

bool FileFilter::contains_pattern(const std::string& text,
                                  const std::string& pattern,
                                  bool case_sensitive) {
    if (pattern.empty()) {
        return true;
    }
    if (case_sensitive) {
        return text.find(pattern) != std::string::npos;
    }
    auto it = std::search(
        text.begin(), text.end(),
        pattern.begin(), pattern.end(),
        [](char a, char b) {
            return std::tolower(static_cast<unsigned char>(a)) ==
                   std::tolower(static_cast<unsigned char>(b));
        });
    return it != text.end();
}

bool FileFilter::is_likely_binary_buffer(const char* data, size_t len) {
    size_t check_len = std::min(len, static_cast<size_t>(512));
    for (size_t i = 0; i < check_len; ++i) {
        if (data[i] == '\0') {
            return true;
        }
    }
    return false;
}

int64_t FileFilter::parse_size(const std::string& str) {
    if (str.empty()) return -1;
    std::string s = str;
    // Trim whitespace
    s.erase(0, s.find_first_not_of(" \t"));
    s.erase(s.find_last_not_of(" \t") + 1);
    if (s.empty()) return -1;

    char suffix = static_cast<char>(std::toupper(static_cast<unsigned char>(s.back())));
    uint64_t multiplier = 1;
    std::string num_part = s;

    if (suffix == 'B') {
        num_part.pop_back();
    } else if (suffix == 'K') {
        multiplier = 1024ULL;
        num_part.pop_back();
    } else if (suffix == 'M') {
        multiplier = 1024ULL * 1024ULL;
        num_part.pop_back();
    } else if (suffix == 'G') {
        multiplier = 1024ULL * 1024ULL * 1024ULL;
        num_part.pop_back();
    }

    if (num_part.empty()) return -1;
    try {
        double val = std::stod(num_part);
        if (val < 0) return -1;
        return static_cast<int64_t>(val * static_cast<double>(multiplier));
    } catch (...) {
        return -1;
    }
}

time_t FileFilter::parse_date(const std::string& str) {
    if (str.empty()) return 0;
    struct tm tm_val{};
    int y = 0, m = 0, d = 0;
    if (std::sscanf(str.c_str(), "%d-%d-%d", &y, &m, &d) != 3) {
        return 0;
    }
    if (y < 1970 || m < 1 || m > 12 || d < 1 || d > 31) {
        return 0;
    }
    tm_val.tm_year = y - 1900;
    tm_val.tm_mon = m - 1;
    tm_val.tm_mday = d;
    tm_val.tm_isdst = -1;
    return std::mktime(&tm_val);
}

std::string FileFilter::format_size(uint64_t bytes) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(1);
    if (bytes < 1024ULL) {
        return std::to_string(bytes) + " B";
    } else if (bytes < 1024ULL * 1024ULL) {
        oss << (static_cast<double>(bytes) / 1024.0) << " KB";
    } else if (bytes < 1024ULL * 1024ULL * 1024ULL) {
        oss << (static_cast<double>(bytes) / (1024.0 * 1024.0)) << " MB";
    } else {
        oss << (static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0)) << " GB";
    }
    return oss.str();
}

std::string FileFilter::format_time(time_t t) {
    if (t <= 0) return "N/A";
    struct tm tm_buf{};
    localtime_r(&t, &tm_buf);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", &tm_buf);
    return std::string(buf);
}

} // namespace os_search
