#pragma once
#include <charconv>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ds::desktop {
// Protect INI syntax for literal filenames and keep ordinary keys readable.
inline std::string position_key(const std::string &name) {
    if (name.empty() || (name.find_first_of("=\r\n") == std::string::npos &&
        name.find_first_of("#[ \t") != 0 && name.find_last_of(" \t") != name.size() - 1 &&
        name.rfind("@@", 0) != 0)) return name;
    constexpr char hex[] = "0123456789abcdef";
    std::string out = "@@";
    for (unsigned char b : name) { out += hex[b >> 4]; out += hex[b & 15]; }
    return out;
}

inline bool read_cell(const std::string &s, int &col, int &row) {
    const char *end = s.data() + s.size();
    auto [mid, ec] = std::from_chars(s.data(), end, col);
    if (ec != std::errc{} || mid == end || *mid != ',') return false;
    auto [last, err] = std::from_chars(mid + 1, end, row);
    return err == std::errc{} && last == end;
}

// Drop order is column-major. Each old cell becomes free when its owner
// moves. At most one cell per existing entry can block the advancing cursor.
class DropSlots {
    size_t first_, cursor_ = 0, index_ = 0;
    int rows_;
    std::unordered_map<std::string_view, size_t> order_;
    std::vector<size_t> release_;

public:
    // The caller retains the filenames for the duration of the drop.
    DropSlots(int col, int row, int rows, const std::vector<std::string> &names, size_t existing)
        : first_(size_t(col) * rows + row), rows_(rows), release_(existing + names.size()) {
        order_.reserve(names.size());
        for (size_t i = 0; i < names.size(); ++i) order_.emplace(names[i], i);
    }
    void occupy(std::string_view name, int col, int row) {
        if (col < 0 || row < 0 || row >= rows_) return;
        size_t pos = size_t(col) * rows_ + row;
        if (pos < first_ || pos - first_ >= release_.size()) return;
        auto it = order_.find(name);
        release_[pos - first_] = it == order_.end() ? release_.size() : it->second;
    }
    std::pair<int, int> next() {
        while (cursor_ < release_.size() && release_[cursor_] > index_) ++cursor_;
        ++index_;
        size_t pos = first_ + cursor_++;
        return {int(pos / rows_), int(pos % rows_)};
    }
};
} // namespace ds::desktop
