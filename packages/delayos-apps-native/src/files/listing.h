// 하는 일: 폴더 하나를 읽어 목록으로 만들고(이름·크기·날짜·종류·아이콘), 파이썬판과 같은 순서로 정렬하고 걸러요.
//          휴지통 목록도 여기서 만들어요. 읽기는 일꾼 스레드에서 부르세요 (느린 드라이브에서 멈출 수 있어요).
// 부르는 곳: src/files/main.cpp (FilesWindow).
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace fui {

struct Entry {
    std::string name, path, kind, icon, size_text, mtime_text, orig;
    bool dir = false, image = false, hidden = false;
    int64_t size = 0;
    double mtime = 0;
};

struct Scan {
    std::vector<Entry> items;       // as read (unsorted)
    std::string err;                // shown as an error toast
    bool isdir = true;
    double took = 0;
};

Scan scan_dir(const std::string &path, bool hidden);
// recursive name search below base (<= 1500 hits); stops early when cancel() turns true
std::vector<Entry> search_tree(const std::string &base, const std::string &text_lower, bool hidden, const std::function<bool()> &cancel);
std::vector<Entry> list_trash(const std::string &filter);
// folders first, then files; key: name | date | type | size (main.py _sorted: natural order for names)
void sort_entries(std::vector<Entry> &items, const std::string &key, bool desc);
std::vector<Entry> filtered(const std::vector<Entry> &items, const std::string &filter_lower);

} // namespace fui
