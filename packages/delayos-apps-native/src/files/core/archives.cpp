// 하는 일: archives.h 의 구현이에요 (libarchive). zip 은 파이썬 zipfile 과 같게(위험한 이름은 건너뜀),
//          tar·7z 등은 tarfile filter="data" 와 같게(위험한 항목이 하나라도 있으면 전부 거부하고 새 폴더를 지움) 풀어요.
// 부르는 곳: core/ops.cpp.
#include "archives.h"
#include "fileops.h"

#include <archive.h>
#include <archive_entry.h>
#include <cerrno>
#include <clocale>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <algorithm>
#include <fcntl.h>
#include <locale.h>
#include <set>
#include <sys/stat.h>
#include <unistd.h>

namespace dsf::core::archive {

namespace {
thread_local int g_skipped = 0;
// libarchive converts names between the archive's charset and the locale of the calling thread. A service or
// a session with the "C" locale cannot represent Korean names (they come back as NULL), so the thread works in
// C.UTF-8 while it reads or writes an archive; names then stay UTF-8 bytes whatever the user's locale is.
struct Utf8Locale {
    locale_t loc = newlocale(LC_CTYPE_MASK, "C.UTF-8", (locale_t)0), old = (locale_t)0;
    Utf8Locale() { if (loc) old = uselocale(loc); }
    ~Utf8Locale() { if (loc) { uselocale(old); freelocale(loc); } }
    Utf8Locale(const Utf8Locale &) = delete;
    Utf8Locale &operator=(const Utf8Locale &) = delete;
};


std::string base_of(const std::string &path) {
    std::string base = splitext(basename(path)).first;
    if (ends(base, ".tar")) base.resize(base.size() - 4);
    return base;
}

// The UTF-8 form first: a zip made with the UTF-8 flag cannot be turned into the process' locale ("C" in a service,
// or a language that is not generated), where the plain getter gives NULL. Names stay bytes: no conversion.
const char *entry_path(struct archive_entry *e) {
    const char *n = archive_entry_pathname_utf8(e);
    return n ? n : archive_entry_pathname(e);
}
const char *entry_symlink(struct archive_entry *e) {
    const char *n = archive_entry_symlink_utf8(e);
    return n ? n : archive_entry_symlink(e);
}
const char *entry_hardlink(struct archive_entry *e) {
    const char *n = archive_entry_hardlink_utf8(e);
    return n ? n : archive_entry_hardlink(e);
}

enum class Mode { Zip, Tar, Raw };

mode_t umask_now() {
    // read, not set: umask() would race with other threads
    std::string st;
    read_file("/proc/self/status", st);
    size_t at = st.find("Umask:");
    if (at == std::string::npos) return 022;
    return (mode_t)strtol(st.c_str() + at + 6, nullptr, 8) & 0777;
}

// zipfile: a name whose normpath starts with ".." or is absolute is skipped ("" = skip)
std::string zip_name(const char *raw) {
    if (!raw || !*raw) return "";
    std::string n = normpath(raw);
    if (starts(n, "..") || n[0] == '/' || n == ".") return "";
    return n;
}

// tarfile filter="data": leading "/" stripped; a name that leaves the target refuses the archive ("" = unsafe)
std::string tar_name(const char *raw) {
    if (!raw) return "";
    std::string_view v(raw);
    while (!v.empty() && v[0] == '/') v.remove_prefix(1);
    if (v.empty()) return ".";
    std::string n = normpath(std::string(v));
    if (n == ".." || starts(n, "../")) return "";
    return n;
}

// a link target must stay inside the target folder (absolute targets are refused, as the data filter does)
bool safe_link(const std::string &member, const char *target, bool hard) {
    if (!target || !*target || target[0] == '/') return false;
    std::string resolved = hard ? normpath(target) : normpath(join(dirname(member), target));
    return !(resolved == ".." || starts(resolved, "../"));
}

bool write_data(struct archive *in, struct archive *out) {
    const void *buf; size_t size; la_int64_t off;
    for (;;) {
        int r = archive_read_data_block(in, &buf, &size, &off);
        if (r == ARCHIVE_EOF) return true;
        if (r < ARCHIVE_WARN) return false;
        if (archive_write_data_block(out, buf, size, off) < ARCHIVE_WARN) return false;
    }
}

struct archive *open_read(const std::string &path, bool raw) {
    struct archive *a = archive_read_new();
    archive_read_support_filter_all(a);
    if (raw) archive_read_support_format_raw(a);
    else archive_read_support_format_all(a);
    if (archive_read_open_filename(a, path.c_str(), 1 << 16) != ARCHIVE_OK) { archive_read_free(a); return nullptr; }
    return a;
}

// a system error keeps its Korean text; libarchive's own (English) messages are never shown
Error la_error(struct archive *a, const std::string &file) {
    int e = archive_errno(a);
    if (e > 0 && e < 200 && e != EILSEQ) return Error::sys(e, file);
    return Error::text(tr("압축을 풀지 못했어요"));
}

Error unsafe_error() { return Error::text(tr("안전하지 않은 항목이 있어 압축을 풀지 않았어요")); }

// extract the members of path below target (created by the caller).
// Zip: like zipfile.extract (unsafe names skipped, every member a plain file or folder, umask modes, no times).
// Tar: like tarfile filter="data" (any unsafe member refuses the whole archive; the caller removes target).
// Raw: one compressed file written as target/raw_name.
bool extract_into(const std::string &path, const std::string &target, Mode mode, const std::string &raw_name, Error &err) {
    struct archive *in = open_read(path, mode == Mode::Raw);
    if (!in) { err = Error::text(tr("압축을 풀지 못했어요")); return false; }
    struct archive *out = archive_write_disk_new();
    int flags = ARCHIVE_EXTRACT_PERM | ARCHIVE_EXTRACT_SECURE_NODOTDOT | ARCHIVE_EXTRACT_SECURE_SYMLINKS;
    if (mode == Mode::Tar) flags |= ARCHIVE_EXTRACT_TIME;
    archive_write_disk_set_options(out, flags);
    archive_write_disk_set_standard_lookup(out);
    const mode_t um = umask_now();
    bool ok = true;
    struct archive_entry *e;
    for (;;) {
        int r = archive_read_next_header(in, &e);
        if (r == ARCHIVE_EOF) break;
        if (r < ARCHIVE_WARN) { err = la_error(in, path); ok = false; break; }
        mode_t type = archive_entry_filetype(e);
        std::string link;                       // zip: a link is written as a file holding its target
        std::string name;
        bool hard = false;
        if (mode == Mode::Raw) {
            name = raw_name;
            type = AE_IFREG;
        } else if (mode == Mode::Zip) {
            name = zip_name(entry_path(e));
            if (name.empty()) { g_skipped++; archive_read_data_skip(in); continue; }
            if (type == AE_IFLNK) { const char *t = entry_symlink(e); link = t ? t : ""; }
            if (type != AE_IFDIR) type = AE_IFREG;
            archive_entry_set_hardlink(e, nullptr);
            archive_entry_set_symlink(e, nullptr);
            archive_entry_set_filetype(e, type);
            if (!link.empty()) archive_entry_set_size(e, (la_int64_t)link.size());
        } else {
            name = tar_name(entry_path(e));
            hard = entry_hardlink(e) != nullptr;
            bool bad = name.empty() || (type != AE_IFREG && type != AE_IFDIR && type != AE_IFLNK && !hard) ||
                       (type == AE_IFLNK && !safe_link(name, entry_symlink(e), false)) ||
                       (hard && !safe_link(name, entry_hardlink(e), true));
            if (bad) { g_skipped++; err = unsafe_error(); ok = false; break; }
            if (hard) archive_entry_set_hardlink(e, (target + "/" + normpath(entry_hardlink(e))).c_str());
        }
        std::string dest = name == "." ? target : target + "/" + name;
        archive_entry_set_pathname(e, dest.c_str());
        mode_t perm = archive_entry_perm(e);
        if (mode != Mode::Tar || type == AE_IFDIR) perm = (type == AE_IFDIR ? 0777 : 0666) & ~um;
        else if (type == AE_IFREG) {
            // filter="data": no setuid/setgid/sticky or group/other write, owner reads and writes, and
            // group/other lose execute when the owner has none
            perm = (perm & 0755) | 0600;
            if (!(perm & 0100)) perm &= ~0011;
        }
        archive_entry_set_perm(e, perm);
        archive_entry_set_uid(e, getuid());
        archive_entry_set_gid(e, getgid());
        r = archive_write_header(out, e);
        if (r < ARCHIVE_WARN) { err = la_error(out, dest); ok = false; break; }
        if (!link.empty()) {
            if (archive_write_data(out, link.data(), link.size()) < 0) { err = la_error(out, dest); ok = false; break; }
        } else if (type == AE_IFREG && !hard) {
            if (!write_data(in, out)) { err = la_error(out, dest); ok = false; break; }
        }
        if (archive_write_finish_entry(out) < ARCHIVE_WARN) { err = la_error(out, dest); ok = false; break; }
    }
    archive_write_close(out);
    archive_write_free(out);
    archive_read_free(in);
    return ok;
}

bool is_zip(const std::string &path) {
    // zipfile.is_zipfile: an end-of-central-directory record (looked for in the last 64 KiB + 22)
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    struct stat st;
    fstat(fd, &st);
    off_t len = std::min<off_t>(st.st_size, 65536 + 22);
    std::string tail(len, '\0');
    bool ok = pread(fd, tail.data(), len, st.st_size - len) == len;
    close(fd);
    if (!ok) return false;
    for (off_t i = len - 22; i >= 0; i--)
        if (tail[i] == 'P' && tail[i + 1] == 'K' && tail[i + 2] == 5 && tail[i + 3] == 6) return true;
    return false;
}

// names of an archive (without extracting); false when it is not an archive libarchive can list
bool list_names(const std::string &path, std::vector<std::string> &names) {
    struct archive *a = open_read(path, false);
    if (!a) return false;
    struct archive_entry *e;
    bool ok = true;
    for (;;) {
        int r = archive_read_next_header(a, &e);
        if (r == ARCHIVE_EOF) break;
        if (r < ARCHIVE_WARN) { ok = false; break; }
        const char *n = entry_path(e);
        names.emplace_back(n ? n : "");
        archive_read_data_skip(a);
    }
    archive_read_free(a);
    return ok;
}
} // namespace

int last_skipped() { return g_skipped; }

bool extractable(std::string_view name) {
    std::string n = lower_ascii(name);
    for (const char *ext : {".zip", ".tar", ".tgz", ".tbz", ".tbz2", ".txz", ".tzst", ".gz", ".bz2", ".xz", ".zst", ".7z"})
        if (ends(n, ext)) return true;
    return false;
}

std::string zip_paths(const std::vector<std::string> &paths, const std::string &dstdir, Error &err) {
    Utf8Locale utf8;
    std::string base;
    if (paths.size() == 1) {
        std::string b = basename(rstrip_slash(paths[0]));
        base = is_dir(paths[0]) ? b : splitext(b).first;
    } else base = tr("압축");
    std::string out = join(dstdir, fileops::unique_name(dstdir, base + ".zip"));
    struct archive *a = archive_write_new();
    archive_write_set_format_zip(a);
    archive_write_set_options(a, "zip:compression=deflate,zip:hdrcharset=UTF-8");
    if (archive_write_open_filename(a, out.c_str()) != ARCHIVE_OK) {
        err = la_error(a, out);
        archive_write_free(a);
        return "";
    }
    bool ok = true;
    // z.write(src, arcname): stat follows links (a link to a folder is one folder entry, to a file its content)
    auto add = [&](const std::string &src, const std::string &arc) -> bool {
        struct stat st;
        if (stat(src.c_str(), &st) != 0) { err = Error::sys(errno, src); return false; }
        struct archive_entry *e = archive_entry_new();
        bool dir = S_ISDIR(st.st_mode);
        archive_entry_set_pathname_utf8(e, (dir ? arc + "/" : arc).c_str());
        archive_entry_set_filetype(e, dir ? AE_IFDIR : AE_IFREG);
        archive_entry_set_perm(e, st.st_mode & 07777);
        archive_entry_set_mtime(e, st.st_mtim.tv_sec, 0);
        archive_entry_set_size(e, dir ? 0 : st.st_size);
        bool good = archive_write_header(a, e) >= ARCHIVE_WARN;
        archive_entry_free(e);
        if (!good) { err = la_error(a, src); return false; }
        if (dir) return true;
        int fd = open(src.c_str(), O_RDONLY | O_CLOEXEC);
        if (fd < 0) { err = Error::sys(errno, src); return false; }
        static thread_local std::vector<char> buf(1 << 20);
        for (;;) {
            ssize_t n = read(fd, buf.data(), buf.size());
            if (n < 0) { if (errno == EINTR) continue; err = Error::sys(errno, src); close(fd); return false; }
            if (n == 0) break;
            if (archive_write_data(a, buf.data(), n) < 0) { err = la_error(a, src); close(fd); return false; }
        }
        close(fd);
        return true;
    };
    std::function<bool(const std::string &, const std::string &)> walk = [&](const std::string &dp, const std::string &rel) -> bool {
        if (!add(dp, rel)) return false;
        bool lok;
        auto names = list_dir(dp, &lok);
        std::vector<std::string> subs;
        for (auto &n : names) {
            std::string p = dp + "/" + n;
            struct stat st;
            if (lstat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) { subs.push_back(n); continue; }
            if (S_ISLNK(st.st_mode) && is_dir(p)) continue;          // os.walk: a link to a folder is not followed
            if (!add(p, rel + "/" + n)) return false;
        }
        for (auto &n : subs) if (!walk(dp + "/" + n, rel + "/" + n)) return false;
        return true;
    };
    for (auto &p : paths) {
        std::string b = basename(abspath(p));
        if (is_real_dir(p)) ok = walk(abspath(p), b);
        else ok = add(p, basename(p));
        if (!ok) break;
    }
    if (archive_write_close(a) != ARCHIVE_OK && ok) { err = la_error(a, out); ok = false; }
    archive_write_free(a);
    if (!ok) { unlink(out.c_str()); return ""; }
    return out;
}

std::string extract_here(const std::string &path, Error &err) {
    Utf8Locale utf8;
    g_skipped = 0;
    std::string dstdir = dirname(path), base = base_of(path);
    if (is_zip(path)) {
        std::vector<std::string> names;
        if (!list_names(path, names)) { err = Error::text(tr("압축을 풀지 못했어요")); return ""; }
        std::set<std::string> tops;
        bool slash = false;
        for (auto &n : names) {
            if (n.empty()) continue;
            tops.insert(split(n, '/')[0]);
            if (n.find('/') != std::string::npos) slash = true;
        }
        std::string target;
        if (tops.size() == 1 && slash) {
            target = dstdir;
            if (exists(join(dstdir, *tops.begin()))) target = join(dstdir, fileops::unique_name(dstdir, base));
        } else target = join(dstdir, fileops::unique_name(dstdir, base));
        if (target != dstdir && mkdir(target.c_str(), 0777) != 0) { err = Error::sys(errno, target); return ""; }
        if (!extract_into(path, target, Mode::Zip, "", err)) return "";
        return target;
    }
    std::vector<std::string> names;
    if (!list_names(path, names) || names.empty()) {
        // one compressed file, not an archive: file.txt.gz -> file.txt (.zst as well)
        std::string low = lower_ascii(path);
        for (const char *ext : {".gz", ".bz2", ".xz", ".zst"}) {
            size_t el = strlen(ext);
            if (!ends(low, ext)) continue;
            std::string bn = basename(path);
            std::string name = fileops::unique_name(dstdir, bn.substr(0, bn.size() - el));
            if (!extract_into(path, dstdir, Mode::Raw, name, err)) {
                unlink(join(dstdir, name).c_str());
                return "";
            }
            return join(dstdir, name);
        }
        err = Error::text(tr("압축을 풀지 못했어요"));
        return "";
    }
    // tar, 7z and the rest: a new folder next to the archive; nothing is left behind when it fails
    std::string target = join(dstdir, fileops::unique_name(dstdir, base));
    if (mkdir(target.c_str(), 0777) != 0) { err = Error::sys(errno, target); return ""; }
    if (!extract_into(path, target, Mode::Tar, "", err)) {
        Error ignored;
        fileops::delete_forever(target, ignored);
        return "";
    }
    return target;
}

} // namespace dsf::core::archive
