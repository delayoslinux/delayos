// 하는 일: listing.h 의 구현이에요. main.py 의 _scan_run / _item / _sorted / _list_trash 를 그대로 옮겼어요.
// 부르는 곳: src/files/main.cpp.
#include "listing.h"

#include "core/fileops.h"
#include "core/info.h"
#include "core/mime.h"
#include "core/transfer.h"
#include "core/util.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <ctime>
#include <dirent.h>
#include <sys/stat.h>

using namespace dsf::core;

namespace fui {
namespace {

// natural order: text and digit runs compared alternately, text case-insensitively (main.py natural_key)
bool nat_less(const std::string &a, const std::string &b) {
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        bool da = isdigit((unsigned char)a[i]), db = isdigit((unsigned char)b[j]);
        if (da != db) {
            // Python compares [str, int, str ...] lists: a text run sorts before... equal positions have equal types only
            // when both start the same way; "" < int never happens, so fall back to byte order here
            return (unsigned char)a[i] < (unsigned char)b[j];
        }
        if (da) {
            size_t i2 = i, j2 = j;
            while (i2 < a.size() && isdigit((unsigned char)a[i2])) i2++;
            while (j2 < b.size() && isdigit((unsigned char)b[j2])) j2++;
            // compare as numbers without overflow: strip zeros, then length, then digits
            size_t ia = i, jb = j;
            while (ia < i2 - 1 && a[ia] == '0') ia++;
            while (jb < j2 - 1 && b[jb] == '0') jb++;
            size_t la = i2 - ia, lb = j2 - jb;
            if (la != lb) return la < lb;
            int c = a.compare(ia, la, b, jb, lb);
            if (c) return c < 0;
            i = i2; j = j2;
        } else {
            size_t i2 = i, j2 = j;
            while (i2 < a.size() && !isdigit((unsigned char)a[i2])) i2++;
            while (j2 < b.size() && !isdigit((unsigned char)b[j2])) j2++;
            std::string ta = lower_ascii(std::string_view(a).substr(i, i2 - i)), tb = lower_ascii(std::string_view(b).substr(j, j2 - j));
            if (ta != tb) return ta < tb;
            i = i2; j = j2;
        }
    }
    return (a.size() - i) < (b.size() - j);
}

Entry make_entry(const std::string &full, const std::string &name, const struct stat &st, bool is_dir) {
    Entry e;
    e.name = name;
    e.path = full;
    e.dir = is_dir;
    e.size = is_dir ? 0 : (int64_t)st.st_size;
    e.size_text = is_dir ? "" : human_size(e.size);
    e.mtime = (double)st.st_mtim.tv_sec + st.st_mtim.tv_nsec / 1e9;
    e.mtime_text = human_time(e.mtime);
    if (is_dir) { e.kind = tr("폴더"); e.icon = "folder"; }
    else {
        std::string type = mime::for_name(name);
        e.kind = mime::kind_of(full, false, type);
        e.icon = mime::icon_of(full, false, type);
    }
    e.image = info::is_image_name(name);
    e.hidden = !name.empty() && name[0] == '.';
    return e;
}

double trash_date(const std::string &s) {
    struct tm tm{};
    if (!strptime(s.c_str(), "%Y-%m-%dT%H:%M:%S", &tm)) return 0;
    tm.tm_isdst = -1;
    return (double)mktime(&tm);
}
} // namespace

Scan scan_dir(const std::string &path, bool hidden) {
    Scan s;
    double t0 = mono_now();
    struct stat pst;
    s.isdir = stat(path.c_str(), &pst) == 0 && S_ISDIR(pst.st_mode);
    if (!s.isdir) { s.took = mono_now() - t0; return s; }
    DIR *d = opendir(path.c_str());
    if (!d) {
        s.err = errno == EACCES ? tr("이 폴더를 열 수 있는 권한이 없어요") : errtext(errno);
        s.took = mono_now() - t0;
        return s;
    }
    while (struct dirent *de = readdir(d)) {
        std::string name = de->d_name;
        if (name == "." || name == "..") continue;
        if (!hidden && name[0] == '.') continue;
        std::string full = path == "/" ? "/" + name : path + "/" + name;
        struct stat st;
        bool is_dir = false;
        if (stat(full.c_str(), &st) == 0) is_dir = S_ISDIR(st.st_mode);
        else if (lstat(full.c_str(), &st) != 0) continue;
        s.items.push_back(make_entry(full, name, st, is_dir));
    }
    closedir(d);
    s.took = mono_now() - t0;
    return s;
}

std::vector<Entry> list_trash(const std::string &filter) {
    std::vector<Entry> out;
    std::string f = lower_ascii(filter);
    for (auto &t : fileops::trash_items()) {
        std::string name = basename(t.orig);
        if (name.empty()) name = t.tname;
        if (!f.empty() && lower_ascii(name).find(f) == std::string::npos) continue;
        struct stat st;
        if (lstat(t.path.c_str(), &st) != 0) continue;
        struct stat ds;
        bool is_dir = stat(t.path.c_str(), &ds) == 0 && S_ISDIR(ds.st_mode);
        Entry e = make_entry(t.path, name, st, is_dir);
        e.orig = t.orig;
        double md = trash_date(t.date);
        if (md > 0) { e.mtime = md; e.mtime_text = human_time(md); }
        out.push_back(std::move(e));
    }
    return out;
}

void sort_entries(std::vector<Entry> &items, const std::string &key, bool desc) {
    auto less = [&](const Entry &a, const Entry &b) {
        if (key == "date") return a.mtime < b.mtime;
        if (key == "size") return a.size < b.size;
        if (key == "type") return a.kind != b.kind ? a.kind < b.kind : nat_less(a.name, b.name);
        return nat_less(a.name, b.name);
    };
    auto cmp = [&](const Entry &a, const Entry &b) { return desc ? less(b, a) : less(a, b); };
    auto mid = std::stable_partition(items.begin(), items.end(), [](const Entry &e) { return e.dir; });
    std::stable_sort(items.begin(), mid, cmp);
    std::stable_sort(mid, items.end(), cmp);
}

std::vector<Entry> filtered(const std::vector<Entry> &items, const std::string &f) {
    if (f.empty()) return items;
    std::vector<Entry> out;
    for (auto &e : items)
        if (lower_ascii(e.name).find(f) != std::string::npos) out.push_back(e);
    return out;
}

} // namespace fui

namespace fui {
std::vector<Entry> search_tree(const std::string &base, const std::string &text, bool hidden, const std::function<bool()> &cancel) {
    std::vector<Entry> out;
    std::vector<std::string> stack{base};
    while (!stack.empty() && out.size() < 1500) {
        if (cancel()) return {};
        std::string dir = stack.back();
        stack.pop_back();
        DIR *d = opendir(dir.c_str());
        if (!d) continue;
        std::vector<std::string> subdirs;
        while (struct dirent *de = readdir(d)) {
            std::string n = de->d_name;
            if (n == "." || n == ".." || (!hidden && n[0] == '.')) continue;
            std::string full = dir == "/" ? "/" + n : dir + "/" + n;
            struct stat st;
            if (lstat(full.c_str(), &st) != 0) continue;
            bool is_dir = S_ISDIR(st.st_mode);
            if (is_dir) subdirs.push_back(full);
            if (lower_ascii(n).find(text) != std::string::npos) {
                struct stat fs;
                bool real_dir = stat(full.c_str(), &fs) == 0 && S_ISDIR(fs.st_mode);
                out.push_back(make_entry(full, n, stat(full.c_str(), &fs) == 0 ? fs : st, real_dir));
                if (out.size() >= 1500) break;
            }
        }
        closedir(d);
        for (auto it = subdirs.rbegin(); it != subdirs.rend(); ++it) stack.push_back(*it);
    }
    return out;
}
} // namespace fui
