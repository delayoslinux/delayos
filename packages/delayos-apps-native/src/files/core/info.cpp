// 하는 일: info.h 의 구현이에요.
// 부르는 곳: 화면(S2)의 Backend.
#include "info.h"
#include "fileops.h"
#include "mime.h"
#include "util.h"

#include <algorithm>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace dsf::core::info {

std::vector<Crumb> crumbs(const std::string &path) {
    if (path == "home:") return {{tr("홈"), "home:"}};
    if (path == TRASH_URL) return {{tr("휴지통"), TRASH_URL}};
    if (starts(path, "search:")) {
        std::string rest = path.substr(7);
        size_t us = rest.find('\x1f');
        std::string base = us == std::string::npos ? rest : rest.substr(0, us), text = us == std::string::npos ? "" : rest.substr(us + 1);
        auto c = crumbs(base);
        c.push_back({pyfmt(tr("“%s” 검색 결과"), {text}), path});
        return c;
    }
    std::vector<Crumb> out;
    std::string p = path, h = home();
    for (int guard = 0; guard < 4096; guard++) {
        out.push_back({display_name(p), p});
        if (p == h || p == "/" || p.empty()) break;
        p = dirname(p);
    }
    if (path != h && !starts(path, rstrip_slash(h) + "/")) out.back().name = tr("이 컴퓨터");
    std::reverse(out.begin(), out.end());
    return out;
}

bool is_image_name(const std::string &path) {
    static const char *exts[] = {".png", ".jpg", ".jpeg", ".gif", ".bmp", ".webp", ".svg", ".tif", ".tiff", ".ico", ".avif", ".heic", ".jxl"};
    std::string e = lower_ascii(splitext(path).second);
    for (auto *x : exts) if (e == x) return true;
    return false;
}

namespace {
bool text_like(const std::string &t) {
    if (starts(t, "text/")) return true;
    for (auto *x : {"application/json", "application/xml", "application/x-shellscript", "application/javascript", "application/x-yaml",
                    "application/toml", "application/x-desktop"})
        if (starts(t, x)) return true;          // re.match: a prefix ("application/xml-dtd" matches too)
    return false;
}

// the first `chars` characters, UTF-8 with U+FFFD for bad bytes, universal newlines (Python text mode)
std::string preview_text(const std::string &path, size_t chars) {
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return "";
    std::string raw(chars * 4 + 4, '\0');
    ssize_t n = read(fd, raw.data(), raw.size());
    close(fd);
    raw.resize(n > 0 ? n : 0);
    std::string out;
    size_t count = 0;
    for (size_t i = 0; i < raw.size() && count < chars;) {
        unsigned char c = raw[i];
        size_t len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        bool ok = len > 0 && i + len <= raw.size();
        for (size_t k = 1; ok && k < len; k++) ok = ((unsigned char)raw[i + k] >> 6) == 2;
        if (ok && len == 2 && c < 0xc2) ok = false;
        if (!ok) { out += "\xef\xbf\xbd"; i++; count++; continue; }
        if (c == '\r') {
            out += '\n';
            i += (i + 1 < raw.size() && raw[i + 1] == '\n') ? 2 : 1;
            count++;
            continue;
        }
        out.append(raw, i, len);
        i += len;
        count++;
    }
    return out;
}

double btime_or_ctime(const std::string &path, const struct stat &st) {
    struct statx sx;
    if (statx(AT_FDCWD, path.c_str(), AT_SYMLINK_NOFOLLOW, STATX_BTIME, &sx) == 0 && (sx.stx_mask & STATX_BTIME))
        return sx.stx_btime.tv_sec + sx.stx_btime.tv_nsec / 1e9;
    return st.st_ctim.tv_sec + st.st_ctim.tv_nsec / 1e9;
}
} // namespace

Info info(const std::string &path, bool show_hidden) {
    Info d;
    struct stat st;
    if (lstat(path.c_str(), &st) != 0) return d;
    d.ok = true;
    d.is_dir = is_dir(path);
    d.path = path;
    d.name = d.is_dir ? display_name(path) : basename(path);
    if (d.name.empty()) d.name = path;
    d.kind = mime::kind_of(path, d.is_dir);
    d.icon = mime::icon_of(path, d.is_dir);
    auto t = [](const struct timespec &ts) { return ts.tv_sec + ts.tv_nsec / 1e9; };
    d.modified = human_time(t(st.st_mtim));
    d.created = human_time(btime_or_ctime(path, st));
    d.opened = human_time(t(st.st_atim));
    std::string where;
    for (auto &c : crumbs(dirname(path))) { if (!where.empty()) where += " \xe2\x80\xba "; where += c.name; }
    d.where = where;
    d.size = human_size(st.st_size);
    d.bytes = st.st_size;
    d.modified_long = human_time(t(st.st_mtim), true);
    d.is_image = is_image_name(path);
    if (dirname(path) == fileops::trash_files()) {
        // only this item's .trashinfo (not the whole trash at every selection inside it)
        fileops::TrashItem ti;
        if (fileops::trash_item(basename(path), ti)) {
            d.name = basename(ti.orig);
            d.where = pyfmt(tr("휴지통 (원래 위치: %s)"), {dirname(ti.orig)});
        }
    }
    if (d.is_dir) {
        int n = 0;
        for (auto &x : list_dir(path)) if (show_hidden || x[0] != '.') n++;
        d.contains = pyfmt(tr("항목 %d개"), {n});
    } else {
        d.mime = mime::for_file(path);
        if (text_like(d.mime) || mime::inherits(d.mime, "text/plain")) {
            d.is_text = true;
            d.preview = preview_text(path, 4000);
        }
    }
    return d;
}

} // namespace dsf::core::info
