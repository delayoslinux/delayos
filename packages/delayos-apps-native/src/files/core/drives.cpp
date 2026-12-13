// 하는 일: drives.h 의 구현이에요. 목록 읽기는 /proc/mounts + lsblk (파이썬과 같은 인자·같은 거르기),
//          감시는 자기 스레드의 poll() 하나, 연결·꺼내기는 UDisks2 D-Bus (안 되면 udisksctl).
// 부르는 곳: 화면(S2)의 Backend.
#include "drives.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <functional>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <systemd/sd-bus.h>
#include <unistd.h>

namespace dsf::core::drives {

static std::string realpath_s(const std::string &p);
namespace {
const char *DOT = "  \xc2\xb7  ";       // "  ·  "

std::string total_free_text(int64_t total, int64_t free) {
    return pyfmt_named(tr("%(total)s 중 %(free)s 사용 가능"), {{"total", human_size(total)}, {"free", human_size(free)}});
}

bool media_mount(std::string_view m) { return starts(m, "/run/media/") || starts(m, "/media/") || starts(m, "/mnt/"); }

// lsblk -J tree flattened (children after their parent)
std::vector<Json> lsblk_flat(int timeout = 5) {
    Proc r = run({"lsblk", "-J", "-b", "-p", "-o", "PATH,LABEL,SIZE,FSTYPE,MOUNTPOINT,RM,HOTPLUG,TRAN,TYPE,PKNAME"}, timeout);
    std::vector<Json> flat;
    bool ok = false;
    Json j = Json::parse(r.out.empty() ? "{}" : r.out, &ok);
    if (!ok) return flat;
    std::function<void(const Json &)> walk = [&](const Json &lst) {
        for (auto &d : lst.items()) { flat.push_back(d); walk(d["children"]); }
    };
    walk(j["blockdevices"]);
    return flat;
}
const Json *by_path(const std::vector<Json> &flat, const std::string &p) {
    if (p.empty()) return nullptr;
    for (auto &d : flat) if (d["path"].str() == p) return &d;
    return nullptr;
}
bool removable_entry(const Json &d, const Json &top) {
    return d["rm"].truthy() || d["hotplug"].truthy() || top["rm"].truthy() || top["hotplug"].truthy() || top["tran"].str() == "usb";
}

// ---------------------------------------------------------------- UDisks2 over D-Bus
struct Bus {
    sd_bus *b = nullptr;
    Bus() { if (sd_bus_open_system(&b) < 0) b = nullptr; }
    ~Bus() { if (b) sd_bus_flush_close_unref(b); }
};
constexpr uint64_t DBUS_TIMEOUT = 30ull * 1000000;

int append_opts(sd_bus_message *m) {
    int r = sd_bus_message_open_container(m, 'a', "{sv}");
    if (r >= 0) r = sd_bus_message_append(m, "{sv}", "auth.no_user_interaction", "b", 1);
    if (r >= 0) r = sd_bus_message_close_container(m);
    return r;
}
// "/org/freedesktop/UDisks2/block_devices/sdb1" for /dev/sdb1, "" when udisks does not know it
std::string resolve_block(sd_bus *bus, const std::string &dev, std::string &error) {
    sd_bus_message *m = nullptr, *reply = nullptr;
    sd_bus_error e = SD_BUS_ERROR_NULL;
    std::string out;
    int r = sd_bus_message_new_method_call(bus, &m, "org.freedesktop.UDisks2", "/org/freedesktop/UDisks2/Manager",
                                           "org.freedesktop.UDisks2.Manager", "ResolveDevice");
    if (r >= 0) r = sd_bus_message_open_container(m, 'a', "{sv}");
    if (r >= 0) r = sd_bus_message_append(m, "{sv}", "path", "s", dev.c_str());
    if (r >= 0) r = sd_bus_message_close_container(m);
    if (r >= 0) r = sd_bus_message_append(m, "a{sv}", 0);
    if (r >= 0) r = sd_bus_call(bus, m, DBUS_TIMEOUT, &e, &reply);
    if (r < 0) error = e.message ? e.message : strerror(-r);
    else {
        const char *p = nullptr;
        if (sd_bus_message_enter_container(reply, 'a', "o") >= 0 && sd_bus_message_read(reply, "o", &p) > 0 && p) out = p;
    }
    sd_bus_error_free(&e);
    sd_bus_message_unref(m);
    sd_bus_message_unref(reply);
    if (out.empty() && error.empty()) error = "unknown device " + dev;
    return out;
}
// call iface.method(a{sv} options) on obj; reply kept for the caller (may be null)
int call_opts(sd_bus *bus, const std::string &obj, const char *iface, const char *method, sd_bus_message **reply, sd_bus_error *e) {
    sd_bus_message *m = nullptr;
    int r = sd_bus_message_new_method_call(bus, &m, "org.freedesktop.UDisks2", obj.c_str(), iface, method);
    if (r >= 0) r = append_opts(m);
    if (r >= 0) r = sd_bus_call(bus, m, DBUS_TIMEOUT, e, reply);
    sd_bus_message_unref(m);
    return r;
}
std::string drive_of(sd_bus *bus, const std::string &block) {
    sd_bus_error e = SD_BUS_ERROR_NULL;
    std::string out;
    sd_bus_message *reply = nullptr;
    if (sd_bus_get_property(bus, "org.freedesktop.UDisks2", block.c_str(), "org.freedesktop.UDisks2.Block", "Drive", &e, &reply, "o") >= 0) {
        const char *p = nullptr;
        if (sd_bus_message_read(reply, "o", &p) > 0 && p && strcmp(p, "/")) out = p;
    }
    sd_bus_message_unref(reply);
    sd_bus_error_free(&e);
    return out;
}
std::string last_line(const std::string &s) {
    std::string t = strip(s);
    size_t n = t.rfind('\n');
    return n == std::string::npos ? t : t.substr(n + 1);
}
} // namespace

std::string unescape_mount(std::string_view s) {
    std::string r;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '\\' && i + 3 < s.size() && s[i + 1] >= '0' && s[i + 1] <= '3' &&
            s[i + 2] >= '0' && s[i + 2] <= '7' && s[i + 3] >= '0' && s[i + 3] <= '7') {
            r += (char)((s[i + 1] - '0') * 64 + (s[i + 2] - '0') * 8 + (s[i + 3] - '0'));
            i += 3;
        } else r += s[i];
    }
    return r;
}

std::vector<Drive> read_drives(const std::string &mounts) {
    std::vector<Drive> out;
    std::vector<std::string> seen;
    for (auto &line : split(mounts, '\n')) {
        std::vector<std::string> parts;
        for (auto &p : split(line, ' ')) if (!p.empty()) parts.push_back(p);
        if (parts.size() < 2) continue;
        std::string dev = parts[0], mnt = unescape_mount(parts[1]);
        if (!media_mount(mnt) || !starts(dev, "/dev/")) continue;
        struct statvfs st;
        if (statvfs(mnt.c_str(), &st) != 0) continue;        // one unreadable mount must not drop the others
        int64_t total = (int64_t)st.f_blocks * st.f_frsize, free = (int64_t)st.f_bavail * st.f_frsize;
        seen.push_back(dev);
        Drive d;
        d.name = basename(mnt); d.path = mnt; d.device = dev; d.mounted = true;
        d.used = total ? 1.0 - (double)free / total : 0;
        d.text = total_free_text(total, free);
        out.push_back(std::move(d));
    }
    auto flat = lsblk_flat();
    for (auto &d : out) {                  // removable for the mounted ones: the same rule as the unmounted list
        const Json *e = by_path(flat, d.device);
        if (!e) e = by_path(flat, realpath_s(d.device));
        if (!e) continue;
        const Json *top = by_path(flat, (*e)["pkname"].str());
        d.removable = removable_entry(*e, top ? *top : *e);
    }
    static const char *skip_fs[] = {"swap", "crypto_LUKS", "LVM2_member", "linux_raid_member", "iso9660", "udf"};
    for (auto &d : flat) {
        std::string type = d["type"].str(), path = d["path"].str();
        if ((type != "part" && type != "disk") || d["mountpoint"].truthy() || std::find(seen.begin(), seen.end(), path) != seen.end()) continue;
        std::string fs = d["fstype"].str();
        if (fs.empty() || std::find_if(std::begin(skip_fs), std::end(skip_fs), [&](const char *s) { return fs == s; }) != std::end(skip_fs)) continue;
        const Json *top = by_path(flat, d["pkname"].str());
        if (!removable_entry(d, top ? *top : d)) continue;
        Drive x;
        x.name = d["label"].str().empty() ? tr("USB 드라이브") : d["label"].str();
        x.device = path;
        x.removable = true;
        int64_t size = d["size"].type() == Json::Str ? atoll(d["size"].str().c_str()) : d["size"].i();
        x.text = human_size(size) + DOT + tr("두 번 눌러 연결");
        out.push_back(std::move(x));
    }
    return out;
}

// ---------------------------------------------------------------- monitor
DriveMonitor::~DriveMonitor() { stop(); }

void DriveMonitor::start(Changed cb) {
    if (th_.joinable()) return;
    cb_ = std::move(cb);
    wake_ = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    stop_ = false;
    force_ = true;
    th_ = std::thread([this] { loop(); });
}
void DriveMonitor::stop() {
    if (!th_.joinable()) return;
    stop_ = true;
    uint64_t one = 1;
    (void)!write(wake_, &one, sizeof one);
    th_.join();
    close(wake_);
    wake_ = -1;
}
void DriveMonitor::set_exposed(bool e) {
    exposed_ = e;
    if (e && wake_ >= 0) { uint64_t one = 1; (void)!write(wake_, &one, sizeof one); }
}
void DriveMonitor::refresh() {
    force_ = true;
    if (wake_ >= 0) { uint64_t one = 1; (void)!write(wake_, &one, sizeof one); }
}
std::vector<Drive> DriveMonitor::list() const { std::lock_guard<std::mutex> g(mu_); return list_; }

void DriveMonitor::poll(bool force) {
    std::string m, ids;
    read_file("/proc/mounts", m);
    auto names = list_dir("/dev/disk/by-id");
    std::sort(names.begin(), names.end());
    for (auto &n : names) { ids += n; ids += '\n'; }
    std::string sig = m + '\x1f' + ids;
    if (!force && have_sig_ && sig == sig_) return;
    sig_ = sig;
    have_sig_ = true;
    auto l = read_drives(m);
    {
        std::lock_guard<std::mutex> g(mu_);
        list_ = l;
    }
    if (cb_) cb_(l);
}

void DriveMonitor::loop() {
    const char *byid = "/dev/disk/by-id";
    int mfd = open("/proc/self/mounts", O_RDONLY | O_CLOEXEC);
    int ifd = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
    const uint32_t mask = IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_DELETE_SELF | IN_ATTRIB;
    int wid = -1;
    if (ifd >= 0 && is_dir(byid)) {
        wid = inotify_add_watch(ifd, byid, mask);
        inotify_add_watch(ifd, "/dev/disk", mask);
    }
    watching_ = mfd >= 0 && wid >= 0;
    long deadline_ms = -1;          // debounce: read 0.3 s after the last event
    struct timespec t0;
    auto ms = [&] { clock_gettime(CLOCK_MONOTONIC, &t0); return t0.tv_sec * 1000L + t0.tv_nsec / 1000000L; };
    long next_fallback = ms() + 2000;
    while (!stop_) {
        if (force_.exchange(false)) { if (exposed_) poll(true); else stale_ = true; }
        int timeout = -1;
        long now = ms();
        if (deadline_ms >= 0) timeout = (int)std::max(0L, deadline_ms - now);
        if (!watching_) {
            int fb = (int)std::max(0L, next_fallback - now);
            timeout = timeout < 0 ? fb : std::min(timeout, fb);
        }
        struct pollfd fds[3] = {{wake_, POLLIN, 0}, {mfd, POLLPRI, 0}, {ifd, POLLIN, 0}};
        int n = ::poll(fds, 3, timeout);
        if (n < 0 && errno != EINTR) break;
        if (stop_) break;
        bool event = false;
        if (n > 0 && (fds[0].revents & POLLIN)) {
            uint64_t v; (void)!read(wake_, &v, sizeof v);
            if (exposed_ && stale_.exchange(false)) poll(false);
        }
        if (n > 0 && (fds[1].revents & (POLLPRI | POLLERR))) event = true;
        if (n > 0 && (fds[2].revents & POLLIN)) {
            char buf[4096];
            while (read(ifd, buf, sizeof buf) > 0) {}
            event = true;
            if (!is_dir(byid)) wid = -1;
            else wid = inotify_add_watch(ifd, byid, mask);   // udev made the folder again
        }
        if (event) {
            if (exposed_) deadline_ms = ms() + 300;
            else stale_ = true;          // hidden: read once when the window is shown again
        }
        now = ms();
        if (deadline_ms >= 0 && now >= deadline_ms) { deadline_ms = -1; poll(false); }
        if (!watching_ && now >= next_fallback) { next_fallback = now + 2000; if (exposed_) poll(false); }
    }
    if (mfd >= 0) close(mfd);
    if (ifd >= 0) close(ifd);
}

// ---------------------------------------------------------------- mount / eject
// where a device is mounted now (first line of /proc/mounts for it), "" when it is not
static std::string mount_point_of(const std::string &dev) {
    std::string m;
    read_file("/proc/mounts", m);
    std::string real = realpath_s(dev);
    for (auto &line : split(m, '\n')) {
        auto parts = split(line, ' ');
        if (parts.size() < 2) continue;
        if (parts[0] == dev || parts[0] == real) return unescape_mount(parts[1]);
    }
    return "";
}

MountResult mount(const std::string &dev) {
    MountResult res;
    Bus bus;
    std::string error;
    if (bus.b) {
        std::string obj = resolve_block(bus.b, dev, error);
        if (!obj.empty()) {
            sd_bus_message *reply = nullptr;
            sd_bus_error e = SD_BUS_ERROR_NULL;
            if (call_opts(bus.b, obj, "org.freedesktop.UDisks2.Filesystem", "Mount", &reply, &e) >= 0) {
                const char *p = nullptr;
                if (sd_bus_message_read(reply, "s", &p) > 0 && p) { res.ok = true; res.mount_point = p; }
            } else if (e.name && !strcmp(e.name, "org.freedesktop.UDisks2.Error.AlreadyMounted")) {
                // the desktop mounted it a moment ago (plugged in, then double-clicked): that is what the user wanted
                res.mount_point = mount_point_of(dev);
                res.ok = !res.mount_point.empty();
            } else error = e.message ? e.message : "";
            sd_bus_message_unref(reply);
            sd_bus_error_free(&e);
        }
    }
    if (!res.ok && !bus.b) {             // no system bus: the command line tool, as the Python app did
        Proc r = run({"udisksctl", "mount", "-b", dev, "--no-user-interaction"}, 30);
        std::string o = strip(r.out);
        size_t at = o.rfind(" at /");
        if (r.rc == 0 && at != std::string::npos) {
            res.mount_point = o.substr(at + 4);
            if (ends(res.mount_point, ".")) res.mount_point.pop_back();
            res.ok = true;
        } else error = last_line(r.err);
    }
    if (!res.ok) res.error = tr("드라이브를 연결하지 못했어요");        // UDisks' own text is English: not shown
    return res;
}

EjectResult eject(const std::string &path, const std::vector<Drive> &list) {
    EjectResult res;
    std::string dev = starts(path, "/dev/") ? path : "";
    bool rem = !dev.empty();
    if (dev.empty())
        for (auto &d : list) if (d.path == path) { dev = d.device; rem = d.removable; }
    if (dev.empty()) return res;
    Bus bus;
    bool ok = false, busy = false;
    std::string obj, err;
    if (bus.b) {
        obj = resolve_block(bus.b, dev, err);
        if (!obj.empty()) {
            sd_bus_error e = SD_BUS_ERROR_NULL;
            if (call_opts(bus.b, obj, "org.freedesktop.UDisks2.Filesystem", "Unmount", nullptr, &e) >= 0) ok = true;
            else if (e.name && !strcmp(e.name, "org.freedesktop.UDisks2.Error.NotMounted")) ok = true;
            else busy = true;
            sd_bus_error_free(&e);
        }
    }
    if (!ok && !busy) {
        Proc r = run({"udisksctl", "unmount", "-b", dev, "--no-user-interaction"}, 30);
        ok = r.rc == 0 || lower_ascii(r.err).find("not mounted") != std::string::npos;
    }
    if (ok && rem) {
        // power off only a USB / removable disk (its own flags) none of whose partitions is still mounted
        auto flat = lsblk_flat();
        const Json *e = by_path(flat, dev);
        std::string disk = e ? (*e)["pkname"].str() : "";
        if (disk.empty()) disk = dev;
        const Json *top = by_path(flat, disk);
        bool usb = top && ((*top)["rm"].truthy() || (*top)["hotplug"].truthy() || (*top)["tran"].str() == "usb");
        bool others = false;
        for (auto &d : flat)
            if ((d["path"].str() == disk || d["pkname"].str() == disk) && d["mountpoint"].truthy()) others = true;
        if (usb && !others && (*top)["type"].str() == "disk") {
            bool done = false;
            if (bus.b) {
                std::string dobj = obj.empty() ? "" : drive_of(bus.b, obj);
                if (!dobj.empty()) {
                    sd_bus_error e2 = SD_BUS_ERROR_NULL;
                    done = call_opts(bus.b, dobj, "org.freedesktop.UDisks2.Drive", "PowerOff", nullptr, &e2) >= 0;
                    sd_bus_error_free(&e2);
                }
            }
            if (!done) done = run({"udisksctl", "power-off", "-b", disk, "--no-user-interaction"}, 30).rc == 0;
            res.powered_off = done;
        }
    }
    if (ok) {
        res.ok = true;
        res.message = tr("이제 안전하게 뺄 수 있어요");
    } else {
        res.error = tr("사용 중인 파일이 있어 꺼낼 수 없어요. 열린 파일을 닫고 다시 해 보세요");
    }
    return res;
}

// ---------------------------------------------------------------- home drive, drive check, properties
Home home_drive() {
    Home h;
    struct statvfs st;
    if (statvfs(home().c_str(), &st) != 0) return h;
    int64_t total = (int64_t)st.f_blocks * st.f_frsize, free = (int64_t)st.f_bavail * st.f_frsize;
    h.ok = true;
    h.used = total ? 1.0 - (double)free / total : 0;
    h.free = human_size(free);
    h.total = human_size(total);
    h.text = total_free_text(total, free);
    // Python round(): half to even
    double pct = h.used * 100, fl = std::floor(pct);
    long r = (long)fl;
    if (pct - fl > 0.5 || (pct - fl == 0.5 && (r % 2))) r++;
    h.pct = pyfmt(tr("%d%% 사용됨"), {r});
    return h;
}

static bool ismount(const std::string &p) {
    struct stat a, b;
    if (lstat(p.c_str(), &a) != 0 || S_ISLNK(a.st_mode)) return false;
    std::string parent = p + "/..";
    if (lstat(parent.c_str(), &b) != 0) return false;
    return a.st_dev != b.st_dev || a.st_ino == b.st_ino;
}
bool is_drive(const std::string &path) {
    if (path == "/") return true;
    return ismount(path) && media_mount(path);
}

static std::string decode_label(const std::string &n) {
    std::string r;
    for (size_t i = 0; i < n.size(); i++) {
        if (n[i] == '\\' && i + 3 < n.size() && n[i + 1] == 'x' && isxdigit((unsigned char)n[i + 2]) && isxdigit((unsigned char)n[i + 3])) {
            r += (char)strtol(n.substr(i + 2, 2).c_str(), nullptr, 16);
            i += 3;
        } else r += n[i];
    }
    return r;
}
static std::string realpath_s(const std::string &p) {
    char buf[PATH_MAX];
    return realpath(p.c_str(), buf) ? std::string(buf) : abspath(p);
}

Volume volume_info(const std::string &path) {
    Volume v;
    std::string target = path == "/" ? home() : path;
    std::string bm, bfs, bdev, rootdev;
    bool have = false;
    std::string mi;
    if (read_file("/proc/self/mountinfo", mi)) {
        for (auto &line : split(mi, '\n')) {
            size_t sep = line.find(" - ");
            if (sep == std::string::npos) continue;
            std::vector<std::string> left, right;
            for (auto &x : split(line.substr(0, sep), ' ')) if (!x.empty()) left.push_back(x);
            for (auto &x : split(line.substr(sep + 3), ' ')) if (!x.empty()) right.push_back(x);
            if (left.size() < 5 || right.empty()) continue;
            std::string mnt = unescape_mount(left[4]);
            if (mnt == "/" && right.size() > 1) rootdev = right[1];
            if ((target == mnt || starts(target, rstrip_slash(mnt) + "/")) && (!have || mnt.size() >= bm.size())) {
                have = true; bm = mnt; bfs = right[0]; bdev = right.size() > 1 ? right[1] : "";
            }
        }
    }
    std::string mnt = have ? bm : "/", fstype = have ? bfs : "", dev = have ? bdev : "";
    struct statvfs st;
    if (statvfs(mnt.c_str(), &st) != 0) return v;
    if (path == "/" && !dev.empty() && dev == rootdev) mnt = "/";      // /home as a Btrfs subvolume of the system drive
    int64_t total = (int64_t)st.f_blocks * st.f_frsize, free = (int64_t)st.f_bavail * st.f_frsize;
    int64_t used = std::max<int64_t>(0, total - free);
    std::string label, model;
    bool removable = false;
    if (starts(dev, "/dev/")) {
        std::string real = realpath_s(dev);
        for (auto &n : list_dir("/dev/disk/by-label"))
            if (realpath_s("/dev/disk/by-label/" + n) == real) { label = decode_label(n); break; }
        std::string name = basename(real);
        for (int i = 0; i < 4; i++) {
            auto s = list_dir("/sys/class/block/" + name + "/slaves");
            if (s.empty()) break;
            name = s[0];
        }
        std::string parent = basename(dirname(realpath_s("/sys/class/block/" + name)));
        std::string disk = exists("/sys/block/" + parent + "/device") ? parent : name;
        std::string r;
        if (read_file("/sys/block/" + disk + "/removable", r)) {
            removable = strip(r) == "1";
            std::string m;
            if (read_file("/sys/block/" + disk + "/device/model", m)) model = strip(m);
            if (!removable) removable = realpath_s("/sys/block/" + disk).find("/usb") != std::string::npos;
        }
    }
    static const std::pair<const char *, const char *> names[] = {
        {"ext4", "ext4"}, {"btrfs", "Btrfs"}, {"xfs", "XFS"}, {"ntfs3", "NTFS"}, {"ntfs", "NTFS"}, {"fuseblk", "NTFS"},
        {"vfat", "FAT32"}, {"exfat", "exFAT"}, {"f2fs", "F2FS"}, {"iso9660", "ISO 9660"}};
    std::string fs;
    for (auto &[k, n] : names) if (fstype == k) fs = n;
    if (fstype == "overlay") fs = tr("overlay (라이브)");
    if (fs.empty()) { fs = fstype; for (auto &c : fs) c = (char)toupper((unsigned char)c); if (fs.empty()) fs = "\xe2\x80\x94"; }
    v.ok = true;
    v.name = !label.empty() ? label : path == "/" ? tr("로컬 디스크") : (basename(mnt).empty() ? tr("로컬 디스크") : basename(mnt));
    v.kind = removable ? tr("이동식 디스크") : tr("로컬 디스크");
    v.fs = fs;
    v.used = used; v.free = free; v.total = total;
    v.used_bytes = pyfmt(tr("%s바이트"), {group_digits(used)});
    v.free_bytes = pyfmt(tr("%s바이트"), {group_digits(free)});
    v.total_bytes = pyfmt(tr("%s바이트"), {group_digits(total)});
    v.used_text = human_size(used); v.free_text = human_size(free); v.total_text = human_size(total);
    v.ratio = total ? (double)used / total : 0;
    v.device = dev.empty() ? "\xe2\x80\x94" : dev;
    v.mount = mnt;
    v.model = model;
    return v;
}

} // namespace dsf::core::drives
