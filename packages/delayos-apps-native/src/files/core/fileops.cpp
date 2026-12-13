// 하는 일: fileops.h 의 구현이에요 (fileops.py 와 같은 동작, freedesktop 휴지통 규격).
// 부르는 곳: core/ops.cpp, core/transfer.cpp, core/archive.cpp.
#include "fileops.h"

#include <cerrno>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

namespace dsf::core::fileops {

const std::string &trash_dir() { static std::string d = xdg("XDG_DATA_HOME", ".local/share") + "/Trash"; return d; }
const std::string &trash_files() { static std::string d = trash_dir() + "/files"; return d; }
const std::string &trash_info() { static std::string d = trash_dir() + "/info"; return d; }

static std::pair<std::string, std::string> split_tar(const std::string &name) {
    auto [base, ext] = splitext(name);
    if (ends(base, ".tar")) { ext = ".tar" + ext; base.resize(base.size() - 4); }
    return {base, ext};
}

std::string unique_name(const std::string &dir, const std::string &name) {
    if (!lexists(join(dir, name))) return name;
    auto [base, ext] = split_tar(name);
    for (int n = 2;; n++) {
        std::string cand = base + " (" + std::to_string(n) + ")" + ext;
        if (!lexists(join(dir, cand))) return cand;
    }
}

std::string copy_name(const std::string &dir, const std::string &name) {
    auto [base, ext] = split_tar(name);
    return unique_name(dir, pyfmt(tr("%s - 복사본%s"), {base, ext}));
}

void bump_trash_dirsizes() { unlink((trash_dir() + "/directorysizes").c_str()); }

// ---------------------------------------------------------------- copy / delete helpers
void copystat(const std::string &src, const std::string &dst) {
    struct stat st;
    if (lstat(src.c_str(), &st) != 0) return;
    struct timespec ts[2] = {st.st_atim, st.st_mtim};
    utimensat(AT_FDCWD, dst.c_str(), ts, AT_SYMLINK_NOFOLLOW);
    if (!S_ISLNK(st.st_mode)) chmod(dst.c_str(), st.st_mode & 07777);
    char names[8192];
    ssize_t n = llistxattr(src.c_str(), names, sizeof names);
    for (ssize_t i = 0; i < n;) {
        const char *k = names + i;
        char val[65536];
        ssize_t v = lgetxattr(src.c_str(), k, val, sizeof val);
        if (v >= 0) lsetxattr(dst.c_str(), k, val, (size_t)v, 0);
        i += (ssize_t)strlen(k) + 1;
    }
}

static bool copy_file_plain(const std::string &src, const std::string &dst, Error &err) {
    int in = open(src.c_str(), O_RDONLY | O_CLOEXEC);
    if (in < 0) { err = Error::sys(errno, src); return false; }
    struct stat st;
    fstat(in, &st);
    int out = open(dst.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    if (out < 0) { err = Error::sys(errno, dst); close(in); return false; }
    bool cfr = true;
    int64_t done = 0;
    static thread_local std::vector<char> buf;
    for (;;) {
        ssize_t n;
        if (cfr) {
            n = copy_file_range(in, nullptr, out, nullptr, 8 << 20, 0);
            if (n < 0) {
                int e = errno;
                if (!done && (e == EXDEV || e == EINVAL || e == ENOSYS || e == EOPNOTSUPP || e == EPERM || e == EBADF || e == ETXTBSY)) { cfr = false; continue; }
                err = Error::sys(e, src); break;
            }
            if (n == 0 && !done && st.st_size) { cfr = false; continue; }
        } else {
            if (buf.empty()) buf.resize(1 << 20);
            n = read(in, buf.data(), buf.size());
            if (n < 0) { if (errno == EINTR) continue; err = Error::sys(errno, src); break; }
            for (ssize_t off = 0; off < n;) {
                ssize_t w = write(out, buf.data() + off, n - off);
                if (w < 0) { if (errno == EINTR) continue; err = Error::sys(errno, dst); break; }
                off += w;
            }
            if (err) break;
        }
        if (n == 0) break;
        done += n;
    }
    close(in);
    if (close(out) != 0 && !err) err = Error::sys(errno, dst);
    if (err) { unlink(dst.c_str()); return false; }
    copystat(src, dst);
    return true;
}

// shutil.copytree(symlinks=True) / copy2
static bool copy_tree_plain(const std::string &src, const std::string &dst, Error &err) {
    struct stat st;
    if (lstat(src.c_str(), &st) != 0) { err = Error::sys(errno, src); return false; }
    if (S_ISLNK(st.st_mode)) {
        char t[4096];
        ssize_t n = readlink(src.c_str(), t, sizeof t - 1);
        if (n < 0) { err = Error::sys(errno, src); return false; }
        t[n] = 0;
        if (symlink(t, dst.c_str()) != 0) { err = Error::sys(errno, dst); return false; }
        copystat(src, dst);
        return true;
    }
    if (S_ISDIR(st.st_mode)) {
        if (mkdir(dst.c_str(), 0777) != 0) { err = Error::sys(errno, dst); return false; }
        bool ok;
        for (auto &n : list_dir(src, &ok))
            if (!copy_tree_plain(src + "/" + n, dst + "/" + n, err)) return false;
        if (!ok) { err = Error::sys(EACCES, src); return false; }
        copystat(src, dst);
        return true;
    }
    if (S_ISREG(st.st_mode)) return copy_file_plain(src, dst, err);
    if (S_ISFIFO(st.st_mode)) { if (mkfifo(dst.c_str(), st.st_mode & 07777) != 0) { err = Error::sys(errno, dst); return false; } return true; }
    return true;           // sockets and device nodes: skipped
}

// rmtree with the Python onerror (chmod u+rwx, retry once, ignore)
static void rmtree(const std::string &path) {
    bool ok;
    auto names = list_dir(path, &ok);
    if (!ok) { chmod(path.c_str(), S_IRWXU); names = list_dir(path, &ok); }
    for (auto &n : names) {
        std::string p = path + "/" + n;
        if (is_real_dir(p)) { rmtree(p); continue; }
        if (unlink(p.c_str()) != 0) {
            chmod(path.c_str(), S_IRWXU);           // a read-only folder: its entries cannot be removed
            unlink(p.c_str());
        }
    }
    if (rmdir(path.c_str()) != 0) {
        chmod(path.c_str(), S_IRWXU);
        rmdir(path.c_str());
    }
}

bool delete_forever(const std::string &path, Error &err) {
    if (is_real_dir(path)) rmtree(path);
    else if (unlink(path.c_str()) != 0) {
        // os.remove on a symlink to a dir works (unlink); on a real dir it is EISDIR (handled above)
        err = Error::sys(errno, path);
        return false;
    }
    if (starts(path, trash_files() + "/")) unlink((trash_info() + "/" + basename(path) + ".trashinfo").c_str());
    return true;
}

bool move(const std::string &src, const std::string &dst, Error &err) {
    if (rename(src.c_str(), dst.c_str()) == 0) return true;
    int e = errno;
    if (is_link(src)) {
        char t[4096];
        ssize_t n = readlink(src.c_str(), t, sizeof t - 1);
        if (n < 0 || (t[n] = 0, symlink(t, dst.c_str()) != 0)) { err = Error::sys(errno, dst); return false; }
        unlink(src.c_str());
        return true;
    }
    if (is_real_dir(src)) {
        std::string a = abspath(src), b = abspath(dst);
        if (starts(b + "/", a + "/")) {             // shutil: "Cannot move a directory into itself"
            err = Error::text("Cannot move a directory '" + src + "' into itself '" + dst + "'.");
            return false;
        }
        if (!copy_tree_plain(src, dst, err)) {
            if (lexists(dst)) { Error ig; delete_forever(dst, ig); }
            return false;
        }
        rmtree(src);
        return true;
    }
    if (e != EXDEV && !lexists(src)) { err = Error::sys(e, src); return false; }
    if (!copy_tree_plain(src, dst, err)) return false;
    if (unlink(src.c_str()) != 0) { err = Error::sys(errno, src); return false; }
    return true;
}

// ---------------------------------------------------------------- trash (freedesktop Trash spec)
std::string trash(const std::string &path, Error &err) {
    makedirs(trash_files());
    makedirs(trash_info());
    std::string name = basename(rstrip_slash(path)), tname = name;
    for (int n = 2; lexists(trash_files() + "/" + tname) || exists(trash_info() + "/" + tname + ".trashinfo"); n++) {
        auto [base, ext] = splitext(name);
        tname = base + "." + std::to_string(n) + ext;
    }
    // the info file first, then the move; a failed move removes the info file again
    std::string info = trash_info() + "/" + tname + ".trashinfo";
    time_t now = time(nullptr);
    struct tm lt;
    localtime_r(&now, &lt);
    char date[32];
    strftime(date, sizeof date, "%Y-%m-%dT%H:%M:%S", &lt);
    std::string body = "[Trash Info]\nPath=" + url_quote(abspath(path)) + "\nDeletionDate=" + date + "\n";
    int fd = open(info.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
    if (fd < 0) { err = Error::sys(errno, info); return ""; }
    bool wrote = write(fd, body.data(), body.size()) == (ssize_t)body.size();
    if (close(fd) != 0 || !wrote) { int e = errno ? errno : EIO; unlink(info.c_str()); err = Error::sys(e, info); return ""; }
    if (!move(path, trash_files() + "/" + tname, err)) { unlink(info.c_str()); return ""; }
    bump_trash_dirsizes();
    return tname;
}

static bool read_info(const std::string &tname, std::string &orig, std::string &date, int *e = nullptr) {
    std::string data;
    if (!read_file(trash_info() + "/" + tname + ".trashinfo", data)) { if (e) *e = errno; return false; }
    for (auto &line : split(data, '\n')) {
        if (starts(line, "Path=")) orig = url_unquote(strip(line.substr(5)));
        else if (starts(line, "DeletionDate=")) date = strip(line.substr(13));
    }
    return true;
}

bool trash_item(const std::string &tname, TrashItem &out) {
    std::string p = trash_files() + "/" + tname;
    if (!lexists(p)) return false;
    std::string orig, date;
    if (!read_info(tname, orig, date)) return false;
    out = {tname, p, orig, date};
    return true;
}

std::vector<TrashItem> trash_items() {
    std::vector<TrashItem> out;
    if (!is_dir(trash_info())) return out;
    for (auto &fn : list_dir(trash_info())) {
        if (!ends(fn, ".trashinfo")) continue;
        TrashItem t;
        if (trash_item(fn.substr(0, fn.size() - 10), t)) out.push_back(std::move(t));
    }
    return out;
}

std::string restore(const std::string &tname, Error &err) {
    std::string p = trash_files() + "/" + tname, info = trash_info() + "/" + tname + ".trashinfo";
    std::string orig, date;
    int e = 0;
    if (!read_info(tname, orig, date, &e)) { err = Error::sys(e ? e : ENOENT, info); return ""; }
    if (orig.empty()) { err = Error::text(tr("원래 위치를 알 수 없어요")); return ""; }
    std::string d = dirname(orig);
    if (!makedirs(d)) { err = Error::sys(errno, d); return ""; }
    std::string dst = join(d, unique_name(d, basename(orig)));
    if (!move(p, dst, err)) return "";
    unlink(info.c_str());
    bump_trash_dirsizes();
    return dst;
}

void empty_trash() {
    Error ig;
    for (auto &it : trash_items()) delete_forever(it.path, ig);
    for (auto *d : {&trash_files(), &trash_info()})
        if (is_dir(*d))
            for (auto &fn : list_dir(*d)) delete_forever(*d + "/" + fn, ig);
    bump_trash_dirsizes();
}

// ---------------------------------------------------------------- folder size (os.walk order)
static bool walk_size(const std::string &dir, DirSize &d, int64_t limit, const std::atomic<bool> *cancel) {
    bool ok;
    auto names = list_dir(dir, &ok);
    if (!ok) return true;
    std::vector<std::string> subdirs;
    for (auto &n : names) {
        if (cancel && cancel->load()) return false;
        std::string p = dir + "/" + n;
        struct stat st;
        if (lstat(p.c_str(), &st) != 0) { d.files++; if (d.files > limit) { d.more = true; return false; } continue; }
        if (S_ISDIR(st.st_mode)) { subdirs.push_back(p); continue; }
        if (S_ISLNK(st.st_mode) && is_dir(p)) continue;          // os.walk lists a link to a folder as a folder
        d.bytes += st.st_size;
        d.files++;
        if (d.files > limit) { d.more = true; return false; }
    }
    for (auto &s : subdirs)
        if (!walk_size(s, d, limit, cancel)) return false;
    return true;
}
DirSize dir_size(const std::string &path, int64_t limit, const std::atomic<bool> *cancel) {
    DirSize d;
    walk_size(path, d, limit, cancel);
    return d;
}
std::string dir_size_text(const DirSize &d) {
    return pyfmt(tr("%s (파일 %d개%s)"), {human_size(d.bytes), d.files, d.more ? tr(" 이상") : std::string()});
}

} // namespace dsf::core::fileops
