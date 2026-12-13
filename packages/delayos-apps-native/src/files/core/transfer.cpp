// 하는 일: transfer.h 의 구현이에요 (transfer.py 와 같은 순서·같은 기록). copy_file_range 로 복사하고
//          (Btrfs 에서는 순식간), 못 쓰는 곳에서는 1 MiB 읽기·쓰기로 넘어가요.
// 부르는 곳: core/ops.cpp.
#include "transfer.h"
#include "fileops.h"

#include <cerrno>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace dsf::core {

namespace {
constexpr int64_t CHUNK = 8 << 20;
constexpr int64_t SCAN_LIMIT = 200000;
}

double mono_now() {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

bool same_device(const std::string &src, const std::string &dstdir) {
    struct stat a, b;
    return lstat(src.c_str(), &a) == 0 && stat(dstdir.c_str(), &b) == 0 && a.st_dev == b.st_dev;
}

bool inside(const std::string &child, const std::string &parent) {
    std::string c = abspath(child), p = abspath(parent);
    return c == p || starts(c, rstrip_slash(p) + "/");
}

Job::Job(std::vector<std::string> p, std::string d, bool c, Ask ask, Progress progress)
    : paths(std::move(p)), dstdir(std::move(d)), copy(c), ask_(std::move(ask)), progress_(std::move(progress)) {
    count = (int)paths.size();
    started = mono_now();
}

bool Job::check(Error &err) {
    if (cancel.load()) { err = Error(); err.cancelled = true; return false; }
    return true;
}

void Job::tick(int64_t n, const std::string *name, bool force) {
    pos += n;
    if (name) current = *name;
    double now = mono_now();
    // progress at most every 0.08 s: per chunk would flood the window with updates
    if (force || now - last_ > 0.08) {
        last_ = now;
        if (progress_) progress_(*this);
    }
}

bool Job::scan(Error &err) {
    bool renames = !copy;
    if (renames)
        for (auto &p : paths) if (!same_device(p, dstdir)) { renames = false; break; }
    by_bytes = !renames;
    int clash = 0;
    for (auto &p : paths) {
        std::string d = join(dstdir, basename(rstrip_slash(p)));
        if (lexists(d) && abspath(dirname(p)) != abspath(dstdir)) clash++;
    }
    conflicts_left = clash;
    if (renames) { total = (int64_t)paths.size(); return true; }
    int64_t n = 0;
    // os.walk order: a folder's files, then its subfolders (links to folders are not followed or counted)
    std::function<bool(const std::string &)> walk = [&](const std::string &dir) -> bool {
        if (!check(err)) return false;
        bool ok;
        auto names = list_dir(dir, &ok);
        if (!ok) return true;
        std::vector<std::string> subs;
        int64_t files = 0;
        for (auto &nm : names) {
            std::string p = dir + "/" + nm;
            struct stat st;
            if (lstat(p.c_str(), &st) == 0) {
                if (S_ISDIR(st.st_mode)) { subs.push_back(p); continue; }
                if (S_ISLNK(st.st_mode) && is_dir(p)) continue;
                total += st.st_size;
            }
            files++;
        }
        n += files;
        if (n > SCAN_LIMIT) { exact = false; return false; }
        for (auto &s : subs) if (!walk(s)) return false;
        return true;
    };
    for (auto &p : paths) {
        if (!check(err)) return false;
        if (!is_real_dir(p)) {
            struct stat st;
            if (lstat(p.c_str(), &st) == 0) total += st.st_size;
            n++;
            continue;
        }
        if (!walk(p)) {
            if (err) return false;          // cancelled
            if (!exact) return true;        // hit the limit: indeterminate bar
        }
    }
    return true;
}

bool Job::resolve(const std::string &src, const std::string &dst, Choice &out, Error &err) {
    if (has_policy_) { out = policy_; return true; }
    conflicts_left = conflicts_left > 0 ? conflicts_left - 1 : 0;
    Conflict c;
    c.name = basename(dst); c.src = src; c.dst = dst; c.dir = dirname(dst);
    c.is_dir = is_real_dir(src) && is_real_dir(dst);
    c.more = conflicts_left;
    for (auto [side, p] : {std::pair{&c.src_st, &src}, std::pair{&c.dst_st, &dst}}) {
        struct stat st;
        if (lstat(p->c_str(), &st) == 0) *side = {st.st_size, st.st_mtim.tv_sec + st.st_mtim.tv_nsec / 1e9, is_real_dir(*p)};
    }
    auto [choice, to_all] = ask_ ? ask_(c) : std::pair{Choice::Cancel, false};
    if (choice == Choice::Cancel) {
        cancel = true;
        err = Error(); err.cancelled = true;
        return false;
    }
    if (to_all) { has_policy_ = true; policy_ = choice; }
    out = choice;
    return true;
}

bool Job::copy_file(const std::string &src, const std::string &dst, Error &err) {
    std::string name = basename(src);
    int in = open(src.c_str(), O_RDONLY | O_CLOEXEC);
    if (in < 0) { err = Error::sys(errno, src); return false; }
    int out = open(dst.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    if (out < 0) { err = Error::sys(errno, dst); close(in); return false; }
    struct stat st;
    fstat(in, &st);
    int64_t size = st.st_size, done = 0;
    bool cfr = true;
    static thread_local std::vector<char> buf;
    bool ok = true;
    for (;;) {
        if (!check(err)) { ok = false; break; }
        ssize_t n = 0;
        if (cfr) {
            // reflink / server-side copy where the filesystem can (btrfs: instant)
            n = copy_file_range(in, nullptr, out, nullptr, CHUNK, 0);
            if (n < 0) {
                int e = errno;
                if (done || !(e == EXDEV || e == EINVAL || e == ENOSYS || e == EOPNOTSUPP || e == EPERM || e == EBADF || e == ETXTBSY)) {
                    err = Error::sys(e, src); ok = false; break;
                }
                cfr = false;
                continue;
            }
            if (!n && !done && size) { cfr = false; continue; }   // /proc-like or some FUSE/NFS files: 0 at once is not EOF
        } else {
            if (buf.empty()) buf.resize(1 << 20);
            n = read(in, buf.data(), buf.size());
            if (n < 0) { if (errno == EINTR) continue; err = Error::sys(errno, src); ok = false; break; }
            for (ssize_t off = 0; off < n;) {
                ssize_t w = write(out, buf.data() + off, n - off);
                if (w < 0) { if (errno == EINTR) continue; err = Error::sys(errno, dst); ok = false; break; }
                off += w;
            }
            if (!ok) break;
        }
        if (!n) break;
        done += n;
        tick(n, &name);
    }
    if (ok && size == 0) tick(0, &name);
    close(in);
    if (close(out) != 0 && ok) { err = Error::sys(errno, dst); ok = false; }
    if (!ok) { unlink(dst.c_str()); return false; }
    fileops::copystat(src, dst);
    return true;
}

bool Job::copy_tree(const std::string &src, const std::string &dst, Error &err) {
    if (!check(err)) return false;
    struct stat st;
    if (lstat(src.c_str(), &st) != 0) { err = Error::sys(errno, src); return false; }
    if (S_ISLNK(st.st_mode)) {
        char t[4096];
        ssize_t n = readlink(src.c_str(), t, sizeof t - 1);
        if (n < 0) { err = Error::sys(errno, src); return false; }
        t[n] = 0;
        if (symlink(t, dst.c_str()) != 0) { err = Error::sys(errno, dst); return false; }
        return true;
    }
    if (S_ISDIR(st.st_mode)) {
        if (mkdir(dst.c_str(), 0777) != 0) { err = Error::sys(errno, dst); return false; }
        bool ok;
        auto names = list_dir(src, &ok);
        if (!ok) { err = Error::sys(errno ? errno : EACCES, src); return false; }
        for (auto &n : names)
            if (!copy_tree(src + "/" + n, dst + "/" + n, err)) return false;
        fileops::copystat(src, dst);
        return true;
    }
    if (S_ISREG(st.st_mode)) return copy_file(src, dst, err);
    if (S_ISFIFO(st.st_mode) && mkfifo(dst.c_str(), 0666) != 0) { err = Error::sys(errno, dst); return false; }
    return true;                    // sockets and device nodes are skipped
}

bool Job::place(const std::string &src, const std::string &dst, Error &err) {
    std::string name = basename(rstrip_slash(src));
    if (copy) {
        current = name;
        if (!copy_tree(src, dst, err)) {
            Error ig;
            if (lexists(dst)) fileops::delete_forever(dst, ig);     // no half-copied folders left behind
            return false;
        }
        done.push_back({Undo::Copy, dst, ""});
        return true;
    }
    if (rename(src.c_str(), dst.c_str()) == 0) {
        if (!by_bytes) tick(1, &name);
    } else {
        int e = errno;
        if (e != EXDEV) { err = Error::sys(e, src); return false; }
        if (!by_bytes) tick(0, &name);
        if (!copy_tree(src, dst, err)) {
            Error ig;
            if (lexists(dst)) fileops::delete_forever(dst, ig);
            return false;
        }
        if (!fileops::delete_forever(src, err)) return false;
    }
    done.push_back({Undo::Move, src, dst});
    return true;
}

bool Job::discard(const std::string &dst, Error &err) {
    // an item about to be overwritten: to the trash when that is a rename, else deleted
    makedirs(fileops::trash_files());
    if (same_device(dst, fileops::trash_files())) {
        std::string t = fileops::trash(dst, err);
        if (t.empty()) return false;
        done.push_back({Undo::Replaced, dst, t});
        return true;
    }
    return fileops::delete_forever(dst, err);
}

bool Job::merge(const std::string &src, const std::string &dst, Error &err) {
    bool ok;
    auto names = list_dir(src, &ok);
    if (!ok) { err = Error::sys(EACCES, src); return false; }
    // "overwrite" only while merging the folder; the user's own choice comes back after
    bool saved_has = has_policy_;
    Choice saved = policy_;
    if (!has_policy_) { has_policy_ = true; policy_ = Choice::Overwrite; }
    bool good = true;
    for (auto &n : names) {
        transfer(src + "/" + n, dst, err);
        if (err) { good = false; break; }
    }
    has_policy_ = saved_has;
    policy_ = saved;
    if (!good) return false;
    if (!copy) rmdir(src.c_str());
    return true;
}

std::string Job::transfer(const std::string &src, const std::string &dd, Error &err) {
    if (!check(err)) return "";
    std::string name = basename(rstrip_slash(src));
    std::string dst = join(dd, name);
    bool src_dir = is_real_dir(src);
    if (abspath(dirname(rstrip_slash(src))) == abspath(dd)) {
        if (!copy) return "";                         // moved onto its own folder: nothing to do
        dst = join(dd, fileops::copy_name(dd, name));
    } else if (src_dir && inside(dd, src)) {
        err = Error::text(copy ? tr("폴더를 자기 자신 안으로 복사할 수 없어요") : tr("폴더를 자기 자신 안으로 옮길 수 없어요"));
        return "";
    } else if (lexists(dst)) {
        Choice c;
        if (!resolve(src, dst, c, err)) return "";
        if (c == Choice::Skip) { skipped++; return ""; }
        if (c == Choice::Keep) dst = join(dd, fileops::unique_name(dd, name));
        else if (src_dir && is_real_dir(dst)) return merge(src, dst, err) ? dst : "";
        else if (!discard(dst, err)) return "";
    }
    if (!place(src, dst, err)) return "";
    return dst;
}

std::string Job::run(Error &err) {
    if (!scan(err)) return "";
    std::string empty;
    tick(0, &empty, true);
    std::string last;
    for (auto &p : paths) {
        std::string r = transfer(p, dstdir, err);
        if (err) return last;
        if (!r.empty()) last = r;
    }
    tick(0, nullptr, true);
    return last;
}

} // namespace dsf::core
