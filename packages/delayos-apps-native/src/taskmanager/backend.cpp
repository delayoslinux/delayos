// 하는 일: 작업 관리자의 /proc 훑기(Sampler), 숫자 꼴, 시작 앱·서비스 목록과 그 동작, 작업 실행·효율성 모드 도우미예요.
// 부르는 곳: taskmanager/main.cpp (성능 페이지 자료는 perf.cpp). 파이썬 판 main.py 의 Sampler / Backend 를 옮긴 것이에요.
#include "backend.h"
#include <dirent.h>
#include <fcntl.h>
#include <pwd.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
#include <algorithm>
#include <cstdarg>
#include <cstring>
#include <ctime>
#include <cctype>
#include <thread>
#include <unordered_map>
#include "core/i18n.h"
#include "../common/syskit.h"
#include "../common/uikit.h"

extern char **environ;

namespace tmgr {
using sk::tr;

namespace {
const long HZ = sysconf(_SC_CLK_TCK);
const long PAGE = sysconf(_SC_PAGESIZE);
const int NCPU = std::max(1L, sysconf(_SC_NPROCESSORS_ONLN));
const unsigned MYUID = getuid();

double mono() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

// one read() of a small /proc or /sys file: no buffering, no decoding
bool rd(const std::string &path, std::string &out, size_t n = 4096) {
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    out.resize(n);
    ssize_t k = read(fd, out.data(), n);
    close(fd);
    if (k < 0) return false;
    out.resize(size_t(k));
    return true;
}
bool rdall(const std::string &path, std::string &out) {
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    out.clear();
    char buf[65536];
    for (;;) {
        ssize_t k = read(fd, buf, sizeof buf);
        if (k <= 0) break;
        out.append(buf, size_t(k));
    }
    close(fd);
    return true;
}
// Borrow just the required prefix of a procfs row. The caller owns its backing string.
template <size_t N>
bool proc_fields(std::string_view row, std::string_view (&out)[N]) {
    size_t i = 0;
    for (auto &field : out) {
        while (i < row.size() && std::isspace(static_cast<unsigned char>(row[i]))) ++i;
        if (i == row.size()) return false;
        size_t first = i;
        while (i < row.size() && !std::isspace(static_cast<unsigned char>(row[i]))) ++i;
        field = row.substr(first, i - first);
    }
    return true;
}

long long num(std::string_view s) {
    long long v = 0;
    bool neg = false;
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) i++;
    if (i < s.size() && s[i] == '-') { neg = true; i++; }
    for (; i < s.size() && s[i] >= '0' && s[i] <= '9'; i++) v = v * 10 + (s[i] - '0');
    return neg ? -v : v;
}
const char *state_name(char c) {
    switch (c) {
    case 'R': return "running"; case 'S': return "sleeping"; case 'D': return "disk-sleep"; case 'T': return "stopped";
    case 't': return "tracing-stop"; case 'Z': return "zombie"; case 'X': case 'x': return "dead"; case 'I': return "idle";
    case 'P': return "parked"; case 'W': return "waking"; case 'K': return "wake-kill";
    }
    return "sleeping";
}
// UTF-8 safe cut to at most n characters (Python's [:400])
std::string cut_chars(const std::string &s, size_t n) {
    size_t chars = 0, i = 0;
    while (i < s.size()) {
        if (chars == n) return s.substr(0, i);
        unsigned char c = s[i];
        i += c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        chars++;
    }
    return s;
}
} // namespace

std::string fmt(const char *f, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, f);
    vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    return buf;
}

bool is_disk(const std::string &n) {
    for (const char *p : {"sd", "vd", "hd", "xvd"}) {
        if (sk::starts(n, p)) {
            std::string r = n.substr(strlen(p));
            return !r.empty() && std::all_of(r.begin(), r.end(), [](char c) { return c >= 'a' && c <= 'z'; });
        }
    }
    auto digits = [](const std::string &s) { return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; }); };
    if (sk::starts(n, "nvme")) {
        auto k = n.find('n', 4);
        return k != std::string::npos && digits(n.substr(4, k - 4)) && digits(n.substr(k + 1));
    }
    if (sk::starts(n, "mmcblk")) { std::string r = n.substr(6); return r.empty() || digits(r); }
    return false;
}

std::string fmt_mem(double b) {
    double mb = b / 1048576.0;
    return mb >= 1024 ? fmt("%.1f GB", mb / 1024) : fmt("%.1f MB", mb);
}
std::string fmt_bps(double bits) {
    if (bits >= 1e9) return fmt("%.1f Gbps", bits / 1e9);
    if (bits >= 1e6) return fmt("%.1f Mbps", bits / 1e6);
    return fmt("%.0f Kbps", bits / 1e3);
}
std::string fmt_rate(double bps) {
    double mb = bps / 1048576.0;
    if (mb >= 0.1) return fmt("%.1f MB/s", mb);
    if (bps >= 1024) return fmt("%d KB/s", int(bps / 1024));
    return "0 MB/s";
}

// ================================================================ Sampler
std::string Sampler::user_of(unsigned uid) {
    auto it = users_.find(uid);
    if (it != users_.end()) return it->second;
    passwd pw, *res = nullptr;
    char buf[1024];
    std::string u = getpwuid_r(uid, &pw, buf, sizeof buf, &res) == 0 && res ? pw.pw_name : std::to_string(uid);
    users_[uid] = u;
    return u;
}

std::vector<Proc> Sampler::sweep(Totals &tot) {
    double now = mono();
    double dt = prev_t_ >= 0 ? now - prev_t_ : 0;
    std::vector<Proc> procs;
    procs.reserve(raw_.size() + 64);
    std::unordered_map<int, std::pair<double, uint64_t>> cur;
    std::unordered_map<int, Static> st_new;
    std::unordered_map<int, uint64_t> nk;
    std::unordered_map<int, Raw> nraw;
    DIR *dir = opendir("/proc");
    std::string raw, sm, buf;
    while (dir) {
        dirent *de = readdir(dir);
        if (!de) break;
        const char *nm = de->d_name;
        if (nm[0] < '0' || nm[0] > '9') continue;
        int pid = atoi(nm);
        uint64_t ino = de->d_ino;
        // kernel threads (most of /proc on an idle desktop): known by pid + inode, never opened again
        if (auto k = kthreads_.find(pid); k != kthreads_.end() && k->second == ino) { nk[pid] = ino; continue; }
        std::string base = std::string("/proc/") + nm;
        if (!rd(base + "/stat", raw, 2048)) continue;
        // fast path: stat byte for byte as one sweep ago -> the process slept; nothing else is read
        if (auto o = raw_.find(pid); o != raw_.end() && o->second.stat == raw) {
            const Raw &r = o->second;
            const Static &s = static_[pid];
            st_new[pid] = s;
            cur[pid] = {r.cpu_t, r.io};
            nraw[pid] = r;
            Proc p;
            p.pid = pid; p.ppid = r.ppid; p.name = s.name; p.user = s.user; p.status = r.status;
            p.mem = r.mem; p.threads = r.threads; p.nice = r.nice; p.cmd = s.cmd; p.cputime = r.cpu_t;
            procs.push_back(std::move(p));
            continue;
        }
        // the name may hold ")" or spaces: the fields start after the last ")"
        size_t rp = raw.rfind(')');
        if (rp == std::string::npos || rp + 2 > raw.size()) continue;
        std::string_view fs[20];
        if (!proc_fields(std::string_view(raw).substr(rp + 2), fs)) continue;
        int ppid = int(num(fs[1]));
        if (pid == 2 || ppid == 2) { nk[pid] = ino; continue; }
        if (!rd(base + "/statm", sm, 256)) continue;
        std::string_view smf[3];
        if (!proc_fields(sm, smf)) continue;
        std::string start(fs[19]);
        double cpu_t = double(num(fs[11]) + num(fs[12])) / double(HZ);
        double mem = std::max(0.0, double(num(smf[1]) - num(smf[2])) * double(PAGE));
        int nice = int(num(fs[16])), threads = int(num(fs[17]));
        // name and command line: read at the first sight and once more (a fresh fork may still exec)
        Static s;
        auto so = static_.find(pid);
        if (so == static_.end() || so->second.start != start || so->second.seen < 2) {
            size_t lp = raw.find('(');
            std::string comm = lp != std::string::npos && lp < rp ? raw.substr(lp + 1, rp - lp - 1) : "";
            std::string cl;
            rdall(base + "/cmdline", cl);
            std::vector<std::string> cmdl;
            if (!cl.empty()) {
                char sep = cl.back() == '\0' ? '\0' : ' ';
                std::string data = cl;
                if (data.back() == sep) data.pop_back();
                cmdl = sk::split(data, sep);
                if (sep == '\0' && cmdl.size() == 1 && data.find(' ') != std::string::npos) cmdl = sk::split(data, ' ');
            }
            std::string name = comm;
            if (name.size() >= 15)   // comm is cut at 15: the full name from argv[0], or argv[1] for a script (bash /usr/lib/x/long-name)
                for (size_t i = 0; i < std::min<size_t>(4, cmdl.size()); i++) {   // interpreter flags: python3 -s /usr/lib/x
                    std::string ext = sk::basename(cmdl[i]);
                    if (sk::starts(ext, name)) { name = ext; break; }
                }
            if (name.size() >= 15 && name == comm) {   // argv rewritten (setproctitle): the executable file name
                char lb[512]; ssize_t ln = readlink((base + "/exe").c_str(), lb, sizeof lb - 1);
                if (ln > 0) { std::string ext = sk::basename(std::string(lb, size_t(ln))); if (sk::starts(ext, name)) name = ext; }
            }
            s.start = start;
            s.name = name.empty() ? "?" : name;
            if (rd(base + "/status", buf, 2048)) {
                auto k = buf.find("\nUid:");
                if (k != std::string::npos) {
                    unsigned uid = unsigned(num(std::string_view(buf).substr(k + 5)));
                    s.user = user_of(uid);
                    s.mine = uid == MYUID;
                }
            }
            s.cmd = cut_chars(sk::join(cmdl, " "), 400);
            s.seen = so != static_.end() && so->second.start == start ? so->second.seen + 1 : 1;
        } else {
            s = so->second;
        }
        uint64_t io = 0;
        if (s.mine && rd(base + "/io", buf, 512)) {
            for (auto &l : sk::lines(buf))
                if (sk::starts(l, "read_bytes") || sk::starts(l, "write_bytes")) io += uint64_t(num(l.substr(l.find(':') + 1)));
        }
        cur[pid] = {cpu_t, io};
        double cpu = 0, disk = 0;
        if (dt > 0) {
            if (auto pv = prev_.find(pid); pv != prev_.end()) {
                cpu = std::max(0.0, (cpu_t - pv->second.first) / dt / NCPU * 100.0);
                disk = std::max(0.0, (double(io) - double(pv->second.second)) / dt);
            }
        }
        std::string status = state_name(fs[0].empty() ? 'S' : fs[0][0]);
        if (s.seen >= 2) nraw[pid] = Raw{raw, ppid, threads, nice, cpu_t, mem, status, io, true};
        Proc p;
        p.pid = pid; p.ppid = ppid; p.name = s.name; p.user = s.user; p.status = status; p.cpu = cpu; p.mem = mem;
        p.disk = disk; p.threads = threads; p.nice = nice; p.cmd = s.cmd; p.cputime = cpu_t;
        st_new[pid] = std::move(s);
        procs.push_back(std::move(p));
    }
    if (dir) closedir(dir);
    prev_ = std::move(cur);
    prev_t_ = now;
    static_ = std::move(st_new);
    raw_ = std::move(nraw);
    kthreads_ = std::move(nk);
    net_sweep(dt);
    totals(now, dt, tot);
    return procs;
}

// network rate of each process from its TCP connections (`ss -tinp`: bytes_acked + bytes_received; own processes only)
void Sampler::net_sweep(double dt) {
    auto r = sk::sh({"ss", "-tinpHn"}, 3);
    if (r.rc == 127) { pnet.clear(); return; }
    std::map<std::pair<std::string, std::string>, std::pair<int, uint64_t>> socks;
    std::pair<std::string, std::string> key;
    int pid = -1;
    for (auto &line : sk::lines(r.out)) {
        if (line.empty()) continue;
        if (line[0] != ' ' && line[0] != '\t') {
            pid = -1;
            auto f = sk::split_ws(line);
            auto k = line.find("pid=");
            if (f.size() >= 5 && k != std::string::npos) {
                std::string_view v = std::string_view(line).substr(k + 4);
                if (!v.empty() && v[0] >= '0' && v[0] <= '9') { pid = int(num(v)); key = {f[3], f[4]}; }
            }
            continue;
        }
        if (pid < 0) continue;
        uint64_t b = 0;
        for (auto &w : sk::split_ws(line))
            if (sk::starts(w, "bytes_acked:") || sk::starts(w, "bytes_received:")) b += uint64_t(num(w.substr(w.find(':') + 1)));
        socks[key] = {pid, b};
    }
    std::unordered_map<int, double> rates;
    if (socks_valid_ && dt > 0) {
        for (auto &[k, v] : socks) {
            auto o = socks_.find(k);
            double d = o != socks_.end() && o->second.first == v.first ? double(v.second) - double(o->second.second) : double(v.second);
            if (d > 0) rates[v.first] += d / dt;
        }
    }
    socks_ = std::move(socks);
    socks_valid_ = true;
    pnet = std::move(rates);
}

void Sampler::totals(double now, double dt, Totals &tot) {
    std::string s;
    if (rd("/proc/stat", s, 512)) {
        std::string_view f[9];
        if (proc_fields(std::string_view(s).substr(0, s.find('\n')), f)) {
            long long v[8], total = 0;
            for (int i = 0; i < 8; i++) { v[i] = num(f[size_t(i) + 1]); total += v[i]; }
            long long busy = total - v[3] - v[4];
            if (prev_total_ >= 0 && total - prev_total_ > 0)
                tot.cpu = std::round(std::clamp(double(busy - prev_busy_) / double(total - prev_total_) * 100.0, 0.0, 100.0) * 10) / 10;
            prev_busy_ = busy; prev_total_ = total;
        }
    }
    if (rd("/proc/meminfo", s, 16384)) {
        mem.clear();
        for (auto &l : sk::lines(s)) {
            auto k = l.find(':');
            if (k != std::string::npos) mem[l.substr(0, k)] = uint64_t(num(l.substr(k + 1))) * 1024;
        }
        uint64_t total = mem.count("MemTotal") ? mem["MemTotal"] : 0;
        uint64_t avail = mem.count("MemAvailable") ? mem["MemAvailable"] : mem.count("MemFree") ? mem["MemFree"] : 0;
        if (total) tot.mem = std::round((double(total) - double(avail)) / double(total) * 1000.0) / 10;
    }
    if (rdall("/proc/diskstats", s)) {
        disks.clear();
        std::set<std::string> names;
        for (auto &l : sk::lines(s)) {
            std::string_view f[14];
            if (!proc_fields(l, f)) continue;
            disks[std::string(f[2])] = Disk{uint64_t(num(f[5])) * 512, uint64_t(num(f[9])) * 512, uint64_t(num(f[12])),
                               uint64_t(num(f[3]) + num(f[7])), uint64_t(num(f[6]) + num(f[10]))};
            names.emplace(f[2]);
        }
        if (names != disk_names_) {     // a disk came or went: which are whole disks (no loop / zram / dm / md ...)
            disk_names_ = names;
            whole_.clear();
            DIR *d = opendir("/sys/block");
            if (d) {
                while (dirent *e = readdir(d)) {
                    std::string n = e->d_name;
                    if (n[0] == '.') continue;
                    bool skip = false;
                    for (const char *p : {"loop", "zram", "ram", "dm-", "md", "nbd", "sr", "fd"}) if (sk::starts(n, p)) skip = true;
                    if (!skip) whole_.insert(sk::replace_all(n, "!", "/"));
                }
                closedir(d);
            } else {
                for (auto &n : names) if (is_disk(n)) whole_.insert(n);
            }
        }
        long long busy = 0;
        for (auto &[n, dd] : disks) if (whole_.count(n)) busy += (long long)dd.busy;
        if (prev_disk_ >= 0 && dt > 0) tot.disk = std::clamp(double(busy - prev_disk_) / (dt * 1000.0) * 100.0, 0.0, 100.0);
        prev_disk_ = busy;
    }
    if (rdall("/proc/net/dev", s)) {
        nets.clear();
        auto ls = sk::lines(s);
        for (size_t i = 2; i < ls.size(); i++) {
            auto k = ls[i].rfind(':');
            if (k == std::string::npos) continue;
            std::string_view f[9];
            if (!proc_fields(std::string_view(ls[i]).substr(k + 1), f)) continue;
            nets[sk::strip(ls[i].substr(0, k))] = {uint64_t(num(f[8])), uint64_t(num(f[0]))};
        }
        std::vector<std::string> key;
        for (auto &[n, v] : nets) key.push_back(n);
        if (key != nic_key_ || now - nic_t_ > 5.0) {       // link state and speed: every 5 s
            nic.clear();
            std::string fl, op, sp;
            for (auto &n : key) {
                if (!rd("/sys/class/net/" + n + "/flags", fl, 64) || !rd("/sys/class/net/" + n + "/operstate", op, 64)) continue;
                long flags = strtol(fl.c_str(), nullptr, 16);
                op = sk::strip(op);
                int speed = rd("/sys/class/net/" + n + "/speed", sp, 64) ? int(num(sp)) : 0;
                nic[n] = {(flags & 1) && (op == "up" || op == "unknown"), speed > 0 ? speed : 0};
            }
            nic_key_ = key;
            nic_t_ = now;
        }
        long long nbytes = 0;
        for (auto &[n, v] : nets) nbytes += (long long)(v.first + v.second);
        if (prev_net_ >= 0 && dt > 0) {
            double bps = double(nbytes - prev_net_) * 8 / dt;
            int speed = 0;
            for (auto &[n, v] : nic) if (v.first && n != "lo" && v.second > 0) speed = std::max(speed, v.second);
            if (!speed) speed = 1000;
            tot.net = std::clamp(bps / (speed * 1e6) * 100.0, 0.0, 100.0);
        }
        prev_net_ = nbytes;
    }
}

// ================================================================ actions
std::string starttime(int pid) {
    std::string s;
    if (!rd("/proc/" + std::to_string(pid) + "/stat", s, 2048)) return {};
    size_t rp = s.rfind(')');
    if (rp == std::string::npos) return {};
    std::string_view f[20];
    return proc_fields(std::string_view(s).substr(rp + 1), f) ? std::string(f[19]) : std::string();
}

void ioprio_idle(int pid) {
#ifdef SYS_ioprio_set
    syscall(SYS_ioprio_set, 1 /* IOPRIO_WHO_PROCESS */, pid, 3 << 13 /* IOPRIO_CLASS_IDLE */);
#else
    (void)pid;
#endif
}

// shlex.split (POSIX): quotes and backslashes; false on an open quote
static bool shlex_split(const std::string &s, std::vector<std::string> &out) {
    std::string cur;
    bool in = false;
    char q = 0;
    for (size_t i = 0; i < s.size(); i++) {
        char c = s[i];
        if (q == '\'') { if (c == '\'') q = 0; else cur += c; continue; }
        if (q == '"') {
            if (c == '"') q = 0;
            else if (c == '\\' && i + 1 < s.size() && strchr("\\\"$`\n", s[i + 1])) cur += s[++i];
            else cur += c;
            continue;
        }
        if (c == '\'' || c == '"') { q = c; in = true; continue; }
        if (c == '\\') { if (i + 1 < s.size()) { cur += s[++i]; in = true; } continue; }
        if (c == ' ' || c == '\t' || c == '\n') { if (in) { out.push_back(cur); cur.clear(); in = false; } continue; }
        cur += c;
        in = true;
    }
    if (q) return false;
    if (in) out.push_back(cur);
    return true;
}

static bool spawn(const std::vector<std::string> &argv, bool quiet) {
    if (argv.empty()) return false;
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSID);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    if (quiet) {
        posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
        posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    }
    std::vector<char *> av;
    for (auto &a : argv) av.push_back(const_cast<char *>(a.c_str()));
    av.push_back(nullptr);
    pid_t pid;
    int rc = posix_spawnp(&pid, av[0], &fa, &at, av.data(), environ);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&at);
    if (rc != 0) return false;
    std::thread([pid] { int st; waitpid(pid, &st, 0); }).detach();   // no zombie
    return true;
}

bool run_task(const std::string &cmd_in) {
    std::string cmd = sk::strip(cmd_in);
    if (cmd.empty()) return false;
    std::vector<std::string> argv;
    if (shlex_split(cmd, argv) && !argv.empty() && spawn(argv, true)) return true;
    return spawn({"xdg-open", cmd}, false);
}

// ================================================================ 시작 앱
namespace {
const std::set<std::string> VM_AUTOSTART = {"spice-vdagent.desktop", "vboxclient.desktop", "vmware-user.desktop"};
bool in_vm() {
    static int v = -1;
    if (v < 0) { std::string s; v = rdall("/proc/cpuinfo", s) && s.find(" hypervisor") != std::string::npos; }
    return v;
}
bool kconfig_value(const std::string &fname, const std::string &group, const std::string &key, std::string &out) {
    for (const std::string &d : {sk::config_home(), std::string("/etc/xdg")}) {
        std::string s;
        if (!sk::read_file(d + "/" + fname, s)) continue;
        std::string cur;
        for (auto &l0 : sk::lines(s)) {
            std::string l = sk::strip(l0);
            if (sk::starts(l, "[")) { auto e = l.find(']'); cur = l.substr(1, e == std::string::npos ? std::string::npos : e - 1); continue; }
            auto k = l.find('=');
            if (cur == group && k != std::string::npos && sk::strip(l.substr(0, k)) == key) { out = sk::strip(l.substr(k + 1)); return true; }
        }
    }
    return false;
}
bool will_start(const std::string &fn, const sk::Entry &e) {
    if (sk::lower(sk::eget(e, "X-DelayOS-Hide")) == "true") return false;
    if (VM_AUTOSTART.count(fn) && !in_vm()) return false;
    std::string cond = sk::eget(e, "X-KDE-autostart-condition");
    if (std::count(cond.begin(), cond.end(), ':') >= 3) {
        auto p = sk::split(cond, ':');
        std::string def = cond.substr(p[0].size() + p[1].size() + p[2].size() + 3);
        std::string val;
        if (!kconfig_value(p[0], p[1], p[2], val)) val = def;
        std::string v = sk::lower(sk::strip(val));
        if (v != "true" && v != "1" && v != "yes" && v != "on") return false;
    }
    std::string te = sk::eget(e, "TryExec");
    if (!te.empty()) {
        bool ok = te[0] == '/' && access(te.c_str(), X_OK) == 0;
        if (!ok) for (auto &p : sk::split(sk::env("PATH", "/usr/bin"), ':')) if (access((p + "/" + te).c_str(), X_OK) == 0) { ok = true; break; }
        if (!ok) return false;
    }
    std::string need = sk::eget(e, "X-DelayOS-Needs");
    if (!need.empty()) {
        struct stat st{};
        if (stat(sk::expand_user(need).c_str(), &st) != 0 || st.st_size == 0) return false;
    }
    return true;
}
struct Cached { ino_t ino; off_t size; long long mt; sk::Entry e; bool ok; };
std::map<std::string, Cached> g_auto;
bool autostart_entry(const std::string &path, sk::Entry &out) {
    struct stat st{};
    if (stat(path.c_str(), &st) != 0) return sk::parse_desktop(path, out);
    long long mt = (long long)st.st_mtim.tv_sec * 1000000000LL + st.st_mtim.tv_nsec;
    auto it = g_auto.find(path);
    if (it != g_auto.end() && it->second.ino == st.st_ino && it->second.size == st.st_size && it->second.mt == mt) { out = it->second.e; return it->second.ok; }
    sk::Entry e;
    bool ok = sk::parse_desktop(path, e);
    g_auto[path] = {st.st_ino, st.st_size, mt, e, ok};
    out = std::move(e);
    return ok;
}
std::mutex g_pub_mu;
std::map<std::string, std::string> g_pubs;
bool g_pub_started = false;
std::map<std::string, bool> g_unit_want;     // unit -> switched on/off, until systemctl is done
std::string publisher_from(const std::string &pkg, const std::string &url) {
    for (auto &[k, v] : std::vector<std::pair<std::string, std::string>>{{"kde.org", "KDE"}, {"gnome.org", "GNOME"},
             {"freedesktop.org", "freedesktop.org"}, {"mozilla.org", "Mozilla"}, {"delayos", "DelayOS"}})
        if (url.find(k) != std::string::npos) return v;
    return pkg;
}
} // namespace

std::vector<StartRow> startup_apps(const std::vector<Proc> &procs) {
    std::string home_dir = sk::config_home() + "/autostart";
    struct M { sk::Entry e; };
    std::map<std::string, M> entries;
    std::vector<std::string> order;
    for (const std::string &d : {std::string("/etc/xdg/autostart"), home_dir}) {
        for (auto &fn : sk::list_dir(d)) {
            if (!sk::ends(fn, ".desktop")) continue;
            sk::Entry e;
            if (!autostart_entry(d + "/" + fn, e) || e.empty()) continue;
            std::string only = sk::eget(e, "OnlyShowIn");
            auto has_kde = [](const std::string &v) { auto p = sk::split(v, ';'); return std::find(p.begin(), p.end(), "KDE") != p.end(); };
            if ((!only.empty() && !has_kde(only)) || has_kde(sk::eget(e, "NotShowIn"))) {
                if (entries.erase(fn)) order.erase(std::find(order.begin(), order.end(), fn));
                continue;
            }
            auto it = entries.find(fn);
            if (it == entries.end()) { entries[fn] = {e}; order.push_back(fn); }
            else for (auto &[k, v] : e) it->second.e[k] = v;
        }
    }
    std::vector<StartRow> out;
    for (auto &fn : order) {
        const sk::Entry &e = entries[fn].e;
        if (!will_start(fn, e)) continue;
        bool en = sk::lower(sk::eget(e, "Hidden", "false")) != "true" && sk::eget(e, "X-KDE-autostart-enabled", "true") != "false" &&
                  sk::eget(e, "X-GNOME-Autostart-enabled", "true") != "false";
        std::string name = sk::name_of(e);
        // K24: entries of Arch packages without a Korean name
        if (!strcmp(ds::i18n::lang(), "ko") && fn == "xdg-user-dirs.desktop") name = "사용자 폴더 업데이트";
        std::string pub = sk::eget(e, "X-DelayOS-Publisher", sk::eget(e, "X-KDE-Publisher"));
        out.push_back({"xdg:" + fn, name.empty() ? fn.substr(0, fn.size() - 8) : name, sk::eget(e, "Icon"), pub, "", tr("자동 시작"), en});
    }
    // systemd user units the person enabled (default.target.wants), plus switches still on their way
    std::set<std::string> seen;
    auto unit_row = [&](const std::string &u, bool on) {
        auto k = u.rfind('.');
        out.push_back({"unit:" + u, k == std::string::npos ? u : u.substr(0, k), "", "systemd", "", tr("서비스"), on});
    };
    for (auto &u : sk::list_dir(sk::config_home() + "/systemd/user/default.target.wants")) {
        auto w = g_unit_want.find(u);
        if ((w != g_unit_want.end() && !w->second) || seen.count(u)) continue;
        seen.insert(u);
        unit_row(u, true);
    }
    for (auto &[u, on] : g_unit_want) if (on && !seen.count(u)) { seen.insert(u); unit_row(u, true); }
    for (auto &u : sk::split_ws(sk::read_file(sk::config_home() + "/delayos-taskmanager-disabled-units")))
        if (!seen.count(u)) { seen.insert(u); unit_row(u, false); }
    std::sort(out.begin(), out.end(), [](const StartRow &a, const StartRow &b) { return sk::lower(a.name) < sk::lower(b.name); });
    // publishers: pacman, once per run, beside the window; the page reads the list again 2.5 s later
    if (!g_pub_started) {
        g_pub_started = true;
        std::vector<std::string> fns = order;
        std::thread([fns] {
            std::map<std::string, std::string> pubs;
            for (auto &fn : fns) {
                std::string path = "/etc/xdg/autostart/" + fn;
                if (!sk::exists(path)) continue;
                std::string pkg = sk::strip(sk::sh({"pacman", "-Qqo", path}, 3).out);
                if (pkg.empty() || pkg.find('\n') != std::string::npos) continue;
                std::string url;
                for (auto &l : sk::lines(sk::sh({"pacman", "-Qi", pkg}, 3).out))
                    if (sk::starts(l, "URL")) url = sk::strip(l.substr(l.find(':') + 1));
                pubs["xdg:" + fn] = publisher_from(pkg, url);
            }
            std::lock_guard<std::mutex> g(g_pub_mu);
            g_pubs = std::move(pubs);
        }).detach();
    }
    std::map<std::string, double> mem_of;
    for (auto &p : procs) mem_of.emplace(sk::lower(p.name), p.mem);
    std::lock_guard<std::mutex> g(g_pub_mu);
    for (auto &r : out) {
        if (r.publisher.empty()) if (auto it = g_pubs.find(r.id); it != g_pubs.end()) r.publisher = it->second;
        std::string n = sk::lower(r.name);
        auto it = mem_of.find(cut_chars(n, 15));
        // Windows shows a level here; ours is measured: the level from the memory it uses now, and that memory (TM-24)
        if (it != mem_of.end()) {
            double m = it->second;
            r.impact = (m < 50.0 * 1048576 ? tr("낮음") : m < 200.0 * 1048576 ? tr("보통") : tr("높음")) + " (" + fmt_mem(m) + ")";
        } else r.impact = "";
    }
    return out;
}

bool set_startup_enabled(const std::string &sid, bool on, std::function<void(bool)> unit_done) {
    if (sk::starts(sid, "xdg:")) {
        std::string fn = sid.substr(4), d = sk::config_home() + "/autostart";
        sk::mkdirs(d);
        std::string path = d + "/" + fn;
        std::string src = sk::exists(path) ? path : "/etc/xdg/autostart/" + fn, text;
        if (!sk::read_file(src, text)) return false;
        std::string out, hidden = std::string("Hidden=") + (on ? "false" : "true");
        bool done = false, in_main = false;
        for (auto &l : sk::lines(text)) {
            if (sk::starts(l, "[")) {
                if (in_main && !done) { out += hidden + "\n"; done = true; }
                in_main = sk::strip(l) == "[Desktop Entry]";
            }
            if (in_main && (sk::starts(l, "Hidden=") || sk::starts(l, "X-KDE-autostart-enabled=") || sk::starts(l, "X-GNOME-Autostart-enabled="))) {
                if (!done) { out += hidden + "\n"; done = true; }
                continue;
            }
            out += l + "\n";
        }
        if (!done) out += hidden + "\n";
        return sk::write_file(path, out);
    }
    if (sk::starts(sid, "unit:")) {
        std::string unit = sid.substr(5), lst = sk::config_home() + "/delayos-taskmanager-disabled-units";
        auto v = sk::split_ws(sk::read_file(lst));
        std::set<std::string> cur(v.begin(), v.end());
        if (on) cur.erase(unit); else cur.insert(unit);
        sk::write_file(lst, sk::join(std::vector<std::string>(cur.begin(), cur.end()), "\n"));
        g_unit_want[unit] = on;
        auto rc = std::make_shared<int>(0);
        sk::work::run([unit, on, rc] { *rc = sk::sh({"systemctl", "--user", on ? "enable" : "disable", unit}, 30).rc; },
                      [unit, rc, unit_done] { g_unit_want.erase(unit); if (unit_done) unit_done(*rc == 0); });
        return true;
    }
    return false;
}

// ================================================================ 서비스
// N20: Korean descriptions for the services a DelayOS PC runs (systemd has no translated Description=)
static const char *svc_ko(const std::string &u) {
    static const std::unordered_map<std::string, const char *> m = {
        {"alsa-restore", "사운드 카드 상태 저장 및 복원"}, {"alsa-state", "사운드 카드 상태 관리"},
        {"ananicy-cpp", "프로세스 우선순위 자동 조정"}, {"archlinux-keyring-wkd-sync", "패키지 서명 키 새로 고침"},
        {"audit-rules", "감사 규칙 불러오기"}, {"auditd", "보안 감사 로그"}, {"auto-cpufreq", "CPU 속도 자동 조정"},
        {"avahi-daemon", "로컬 네트워크 장치 찾기 (mDNS)"}, {"bluetooth", "Bluetooth 서비스"}, {"cups", "프린터 서비스"},
        {"dbus-broker", "시스템 메시지 버스"}, {"dbus", "시스템 메시지 버스"}, {"fstrim", "SSD 빈 공간 정리 (TRIM)"},
        {"getty@tty1", "텍스트 로그인 (tty1)"}, {"irqbalance", "CPU 코어 간 인터럽트 분산"}, {"ldconfig", "공유 라이브러리 캐시 다시 만들기"},
        {"lm_sensors", "하드웨어 센서"}, {"ModemManager", "모바일 모뎀 관리"}, {"NetworkManager", "네트워크 연결 관리"},
        {"NetworkManager-dispatcher", "네트워크 변경 시 스크립트 실행"}, {"NetworkManager-wait-online", "네트워크 연결 대기"},
        {"plymouth-quit", "부팅 화면 종료"}, {"plymouth-quit-wait", "부팅 화면 종료 대기"}, {"plymouth-start", "부팅 화면 표시"},
        {"polkit", "권한 확인 서비스"}, {"power-profiles-daemon", "전원 모드"}, {"rtkit-daemon", "실시간 우선순위 (오디오)"},
        {"sddm", "로그인 화면"}, {"systemd-journald", "시스템 로그"}, {"systemd-logind", "사용자 로그인 관리"},
        {"systemd-oomd", "메모리 부족 시 자동 정리"}, {"systemd-resolved", "DNS 이름 확인"}, {"systemd-timesyncd", "시간 동기화"},
        {"systemd-udevd", "장치 관리자"}, {"systemd-tmpfiles-setup", "임시 파일과 폴더 만들기"},
        {"systemd-tmpfiles-clean", "임시 파일 정리"}, {"systemd-random-seed", "난수 시드 저장 및 불러오기"},
        {"systemd-remount-fs", "루트 및 커널 파일 시스템 다시 마운트"}, {"systemd-sysctl", "커널 설정 적용"},
        {"systemd-modules-load", "커널 모듈 불러오기"}, {"systemd-update-utmp", "시스템 부팅/종료 기록"},
        {"systemd-user-sessions", "사용자 로그인 허용"}, {"systemd-fsck-root", "루트 파일 시스템 검사"},
        {"systemd-zram-setup@zram0", "압축 메모리 스왑 (zram)"}, {"udisks2", "디스크 관리"}, {"upower", "배터리 및 전원 정보"},
        {"user@1000", "사용자 서비스 관리자"}, {"wpa_supplicant", "Wi-Fi 인증"}, {"iwd", "Wi-Fi 연결"},
        {"vmtoolsd", "VMware 도구"}, {"vmware-vmblock-fuse", "VMware 끌어 놓기 지원"}, {"accounts-daemon", "사용자 계정 정보"},
        {"colord", "디스플레이 색 관리"}, {"fwupd", "펌웨어 업데이트"}, {"flatpak-system-helper", "Flatpak 시스템 도우미"},
        {"packagekit", "패키지 관리 도우미"}, {"switcheroo-control", "그래픽 카드 전환"}, {"thermald", "CPU 온도 관리"},
        {"tlp", "배터리 절약"}, {"snapper-timeline", "스냅샷 타임라인"}, {"snapper-cleanup", "오래된 스냅샷 정리"},
        {"delayos-iw-set-regdomain", "시간대에 맞춰 Wi-Fi 국가 설정"},
        {"delay-autoinstall", "DelayOS 자동 설치"}, {"delay-autoinstall-finalize", "DelayOS: 자동 설치에 쓴 설치 파티션 지우기"},
        {"delay-boot-ok", "DelayOS: 정상 시작을 부트 로더에 알림 (3번 실패하면 복구)"},
        {"delay-boot-ok-mark", "DelayOS: 정상 시작을 부트 로더에 알림"},
        {"delay-cpu-opt", "DelayOS: CPU에 맞춘 패키지로 바꾸기 (설치 후 진행)"},
        {"delay-cpu-performance", "DelayOS: 전원 연결 시 고성능 전원 모드 (선택)"},
        {"delay-display-defaults", "DelayOS: 디스플레이를 기본 해상도와 최고 주사율로 설정"},
        {"delay-dmiinfo", "DelayOS: 작업 관리자용 하드웨어 정보 (메모리·CPU)"},
        {"delay-eac-facts", "DelayOS 안티치트 모드: 부팅 정보 저장"},
        {"delay-firewall", "DelayOS 방화벽 (들어오는 연결: 홈 네트워크와 게임 포트만)"},
        {"delay-firstboot", "DelayOS 첫 부팅 설정"}, {"delay-flatpak-prune", "DelayOS: 쓰지 않는 Flatpak 런타임 지우기"},
        {"delay-greeter-watch", "DelayOS: 로그인 화면 유지"}, {"delay-grub-btrfs", "DelayOS: 스냅샷 부팅 메뉴 다시 만들기"},
        {"delay-hwtier", "DelayOS: 하드웨어 등급 확인"}, {"delay-langpack", "DelayOS: 시스템 언어의 번역 파일과 입력기"},
        {"delay-livelang", "DelayOS: 부팅 메뉴에서 고른 라이브 세션 언어"},
        {"delay-medium-apps", "DelayOS: 설치 미디어에서 설치하지 못한 앱 설치"},
        {"delay-nv-clock", "DelayOS: NVIDIA 데스크톱 최소 클럭 (선택)"},
        {"delay-online-setup", "DelayOS: 인터넷 연결 후 나머지 구성 요소 설치"},
        {"delay-recovery", "DelayOS 복구 메뉴"}, {"delay-render-detect", "DelayOS: 그래픽 렌더링 방식 확인"},
        {"delay-render-verify", "DelayOS: 그래픽 렌더링 방식 다시 확인"},
        {"delay-rtc-windows", "DelayOS: Windows와 같이 쓸 때 하드웨어 시계를 현지 시간으로 (한 번)"},
        {"delay-shell-native", "Delay 셸"}, {"delay-snapshot-boot", "DelayOS: 스냅샷 되돌리기 마무리"},
        {"delay-snapshot-daily", "DelayOS: 매일 시스템 스냅샷"}, {"delay-splash-handoff", "로그인 화면이 뜰 때까지 부팅 화면 유지"},
        {"delay-steam-nocompress", "DelayOS: Steam 라이브러리 압축 끄기 (btrfs)"},
        {"delay-store-prefetch", "DelayOS: 스토어용 Flathub 앱 목록 받기"}, {"delay-update-notify", "DelayOS: 업데이트 알림"},
        {"delay-utab", "DelayOS: 마운트 정보 파일 미리 만들기"},
        {"delay-winsetup-bg", "DelayOS 숨긴 Windows: Windows 다운로드 마무리"},
        {"delay-winsetup-finalize", "DelayOS 숨긴 Windows: 자동 설치 마무리 또는 결과 알림"},
    };
    auto it = m.find(u);
    return it == m.end() ? nullptr : it->second;
}

bool list_services(std::vector<SvcRow> &rows) {
    auto r = sk::sh({"systemctl", "list-units", "--type=service", "--all", "--no-pager", "--plain", "--no-legend"}, 5);
    if (r.rc == 127 || r.rc == 124) return false;
    rows.clear();
    for (auto &line : sk::lines(r.out)) {
        auto f = sk::split_ws(line);
        if (f.size() < 4) continue;
        // description: the rest of the line after the 4th field
        std::string desc;
        size_t pos = 0;
        for (int i = 0; i < 4; i++) { pos = line.find_first_not_of(" \t", pos); pos = line.find_first_of(" \t", pos); }
        if (pos != std::string::npos) desc = sk::strip(line.substr(pos));
        const std::string &sub = f[3];
        std::string state = sub == "running" ? tr("실행 중") : sub == "exited" ? tr("종료됨") : sub == "dead" ? tr("중지됨")
                          : sub == "failed" ? tr("실패") : sub == "auto-restart" ? tr("다시 시작 중") : sub;
        auto k = f[0].rfind('.');
        if (!strcmp(ds::i18n::lang(), "ko")) {
            std::string base = k == std::string::npos ? f[0] : f[0].substr(0, k);
            if (const char *ko = svc_ko(base)) desc = ko;
            // template instances (N20): delay-crashwatch@<unit> -> "...(<unit>)"
            else if (base.compare(0, 17, "delay-crashwatch@") == 0)
                desc = "DelayOS: 충돌하거나 실패한 서비스 알림 (" + base.substr(17) + ")";
        }
        rows.push_back({k == std::string::npos ? f[0] : f[0].substr(0, k), f[0], desc, state, sub == "running"});
    }
    return true;
}

void service_action(const std::string &unit, const std::string &action) {
    // only these actions, and a unit name (never an option). Through delay-sys-helper service-ctl: its polkit action
    // (org.delayos.syshelper.service-ctl) has a Korean message, where "pkexec systemctl" showed polkit's English
    // "run /usr/bin/systemctl as the super user" (TM-25). Plain systemctl is no way: with no tty it does not allow
    // interactive authorization, so it is refused without a prompt.
    if ((action != "start" && action != "stop" && action != "restart") || !sk::ends(unit, ".service") || sk::starts(unit, "-") ||
        unit.find('/') != std::string::npos)
        return;
    sk::detach({"pkexec", "/usr/lib/delayos/delay-sys-helper", "service-ctl", action, unit});
}
} // namespace tmgr
