// Printers through the CUPS command line tools (cupsd is socket-activated: the first call starts it).
// Port of apps/settings/sb/printers.py. Differences on purpose:
//  - discover() and add() no longer run the whole state() (two lpstat processes) just to learn the added URIs,
//    the printer names or the default: each asks lpstat only for what it needs (lpstat -v / -p / -d).
//  - the Python regexes are matched by hand (no std::regex in the binary); each helper says which pattern.
#include "printers.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <set>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>
#include <vector>

extern char **environ;

namespace ds::settings::sb::printers {
namespace {

constexpr const char *HELPER = "/usr/lib/delayos/delay-sys-helper";
constexpr const char *TESTPAGE = "/usr/share/cups/data/testprint";

struct Proc { int rc = 127; std::string out, err; };

std::string py_list(const std::vector<std::string> &v) {
    std::string s = "[";
    for (size_t i = 0; i < v.size(); ++i) s += (i ? ", '" : "'") + v[i] + "'";
    return s + "]";
}

// (rc, stdout, stripped stderr) in the C locale; stdin closed so lpadmin can never wait for a password.
// sb::sh drops stderr, but lpadmin's message is what the page shows, so this runner keeps it apart.
Proc run(const std::vector<std::string> &cmd, int timeout_s = 15) {
    Proc r;
    int po[2], pe[2];
    if (pipe2(po, O_CLOEXEC) != 0) { r.err = strerror(errno); return r; }
    if (pipe2(pe, O_CLOEXEC) != 0) { close(po[0]); close(po[1]); r.err = strerror(errno); return r; }
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&fa, po[1], 1);
    posix_spawn_file_actions_adddup2(&fa, pe[1], 2);
    std::vector<std::string> envv;
    for (char **p = environ; *p; ++p) {
        std::string_view kv(*p);
        if (starts(kv, "LANG=") || starts(kv, "LC_ALL=")) continue;
        envv.emplace_back(kv);
    }
    envv.push_back("LANG=C");
    envv.push_back("LC_ALL=C");
    std::vector<char *> av, ev;
    for (auto &a : cmd) av.push_back(const_cast<char *>(a.c_str()));
    av.push_back(nullptr);
    for (auto &e : envv) ev.push_back(e.data());
    ev.push_back(nullptr);
    pid_t pid = -1;
    int e = cmd.empty() ? EINVAL : posix_spawnp(&pid, av[0], &fa, nullptr, av.data(), ev.data());
    posix_spawn_file_actions_destroy(&fa);
    close(po[1]);
    close(pe[1]);
    if (e != 0) {
        close(po[0]);
        close(pe[0]);
        // the text Python's FileNotFoundError / OSError carried
        r.err = "[Errno " + std::to_string(e) + "] " + strerror(e) + (cmd.empty() ? "" : ": '" + cmd[0] + "'");
        return r;
    }
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(timeout_s);
    bool timed_out = false, o_open = true, e_open = true;
    char buf[65536];
    while (o_open || e_open) {
        auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
        if (left <= 0) { timed_out = true; break; }
        pollfd p[2] = {{o_open ? po[0] : -1, POLLIN, 0}, {e_open ? pe[0] : -1, POLLIN, 0}};
        int n = poll(p, 2, (int)left);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { timed_out = true; break; }
        for (int i = 0; i < 2; ++i) {
            if (!p[i].revents) continue;
            ssize_t got = read(p[i].fd, buf, sizeof buf);
            if (got < 0 && errno == EINTR) continue;
            if (got <= 0) { (i ? e_open : o_open) = false; continue; }
            (i ? r.err : r.out).append(buf, (size_t)got);
        }
    }
    close(po[0]);
    close(pe[0]);
    int st = 0;
    if (timed_out) {
        kill(pid, SIGKILL);
        while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
        r = Proc{};
        r.err = "Command '" + py_list(cmd) + "' timed out after " + std::to_string(timeout_s) + " seconds";
        return r;
    }
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    r.rc = WIFEXITED(st) ? WEXITSTATUS(st) : -WTERMSIG(st);   // Python's returncode: -signal
    r.err = strip(r.err);
    return r;
}

// lpadmin as the user first (members of CUPS' SystemGroup: sys root wheel on Arch), then the helper.
Json admin(const std::vector<std::string> &args, const std::vector<std::string> &helper_args) {
    std::vector<std::string> cmd{"lpadmin"};
    cmd.insert(cmd.end(), args.begin(), args.end());
    Proc a = run(cmd, 60);
    if (a.rc == 0) return Json::obj({{"ok", true}});
    std::string msg = a.err;
    if (!helper_args.empty()) {
        // not allowed as this user (not in CUPS' SystemGroup): the same change as root after the password
        // prompt (delay-sys-helper printer-add / printer-remove)
        std::vector<std::string> pk{"pkexec", HELPER};
        pk.insert(pk.end(), helper_args.begin(), helper_args.end());
        Proc h = run(pk, 600);
        if (h.rc == 0) return Json::obj({{"ok", true}});
        if (h.rc == 126 || h.rc == 127) return Json::obj({{"ok", false}, {"cancelled", true}});   // prompt closed / denied
        if (!h.err.empty()) msg = h.err;
    }
    return Json::obj({{"ok", false}, {"msg", msg}});
}

bool ws(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f'; }

// the run of non-whitespace characters (\S+) at pos
std::string_view token(std::string_view s, size_t pos) {
    size_t e = pos;
    while (e < s.size() && !ws(s[e])) ++e;
    return s.substr(pos, e - pos);
}

// re.match(r"<pre>(\S+)", line) → the token, or "" when there is none
std::string after_prefix(std::string_view line, std::string_view pre) {
    if (!starts(line, pre)) return "";
    return std::string(token(line, pre.size()));
}

// re.match(r"printer (\S+) (?:is (idle)|(now printing)|(disabled))", line): name and state, or false
bool printer_line(std::string_view line, std::string &name, std::string &st) {
    if (!starts(line, "printer ")) return false;
    auto t = token(line, 8);
    if (t.empty() || 8 + t.size() >= line.size() || line[8 + t.size()] != ' ') return false;
    auto rest = line.substr(8 + t.size() + 1);
    if (starts(rest, "is idle")) st = "idle";
    else if (starts(rest, "now printing")) st = "printing";
    else if (starts(rest, "disabled")) st = "stopped";
    else return false;
    name = std::string(t);
    return true;
}

// re.match(r"device for (\S+): (\S+)", line): \S+ backtracks to the ':' that ends the first token
bool device_line(std::string_view line, std::string &name, std::string &uri) {
    if (!starts(line, "device for ")) return false;
    auto t = token(line, 11);
    size_t after = 11 + t.size();
    if (t.size() < 2 || t.back() != ':' || after >= line.size() || line[after] != ' ') return false;
    auto u = token(line, after + 1);
    if (u.empty()) return false;
    name = std::string(t.substr(0, t.size() - 1));
    uri = std::string(u);
    return true;
}

// re.match(r"(\S+)-\d+\s", line): a job line "<printer>-<id>  user  size  date"
bool job_line(std::string_view line, std::string &printer) {
    auto t = token(line, 0);
    if (t.empty() || t.size() >= line.size()) return false;   // \s must follow
    size_t dash = t.rfind('-');
    if (dash == std::string_view::npos || dash == 0 || dash + 1 >= t.size()) return false;
    for (size_t i = dash + 1; i < t.size(); ++i)
        if (t[i] < '0' || t[i] > '9') return false;
    printer = std::string(t.substr(0, dash));
    return true;
}

// re.match(r"(ipps?|dnssd|socket|lpd|http)", uri)
bool net_scheme(std::string_view u) {
    for (const char *p : {"ipp", "dnssd", "socket", "lpd", "http"})
        if (starts(u, p)) return true;
    return false;
}

std::vector<std::string> printer_names() {
    std::vector<std::string> n;
    if (!have("lpstat")) return n;
    std::string name, st;
    for (auto &line : lines(run({"lpstat", "-p"}).out))
        if (printer_line(line, name, st)) n.push_back(name);
    return n;
}

std::string default_printer() {
    if (!have("lpstat")) return "";
    std::string d;
    for (auto &line : lines(run({"lpstat", "-d"}).out)) {
        std::string t = after_prefix(line, "system default destination: ");
        if (!t.empty()) d = t;
    }
    return d;
}

std::set<std::string> printer_uris() {
    std::set<std::string> u;
    if (!have("lpstat")) return u;
    std::string name, uri;
    for (auto &line : lines(run({"lpstat", "-v"}).out))
        if (device_line(line, name, uri)) u.insert(uri);
    return u;
}

std::string safe_name(const std::string &s) {
    // re.sub(r"[^A-Za-z0-9_-]+", "_"): on UTF-8 bytes a run of non-ASCII characters is one run of non-matching
    // bytes, so the result equals Python's on text
    std::string n;
    bool in_run = false;
    for (char c : s) {
        unsigned char u = (unsigned char)c;
        bool keep = (u < 0x80 && isalnum(u)) || c == '_' || c == '-';
        if (keep) { n += c; in_run = false; }
        else if (!in_run) { n += '_'; in_run = true; }
    }
    size_t a = n.find_first_not_of('_'), b = n.find_last_not_of('_');
    n = a == std::string::npos ? "" : n.substr(a, b - a + 1);
    n = n.substr(0, 120);
    return n.empty() ? "Printer" : n;
}

// Python's s[:n] on text: n code points, not bytes
std::string prefix_cp(const std::string &s, size_t n) {
    size_t i = 0, cps = 0;
    while (i < s.size() && cps < n) {
        unsigned char c = (unsigned char)s[i];
        size_t len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
        i = std::min(s.size(), i + len);
        ++cps;
    }
    return s.substr(0, i);
}

// First driver CUPS offers for a printer's IEEE 1284 device id (USB printers without IPP).
std::string driver_for(const std::string &dev_id) {
    if (dev_id.empty()) return "";
    for (auto &line : lines(run({"lpinfo", "--device-id", dev_id, "-m"}, 30).out)) {
        std::string m = line.substr(0, line.find(' '));
        if (!m.empty() && m != "raw" && m != "everywhere") return m;
    }
    return "";
}

} // namespace

Json state() {
    if (!have("lpstat"))
        return Json::obj({{"cups", false}, {"printers", Json::arr()}, {"default", ""}, {"sane", have("scanimage")}});
    Proc a, b;
    parallel({[&] { a = run({"lpstat", "-l", "-p"}); }, [&] { b = run({"lpstat", "-d", "-o", "-v"}); }});
    std::vector<Json> printers;
    for (auto &line : lines(a.out)) {
        std::string name, st;
        if (printer_line(line, name, st)) {
            printers.push_back(Json::obj({{"name", name}, {"state", st}, {"desc", ""}, {"location", ""}, {"model", ""},
                                          {"uri", ""}, {"jobs", 0}, {"reason", ""}}));
            continue;
        }
        if (printers.empty()) continue;
        Json &cur = printers.back();
        std::string s = strip(line);
        auto value = [&] { return strip(std::string_view(s).substr(s.find(':') + 1)); };
        if (starts(s, "Description:")) cur.set("desc", value());
        else if (starts(s, "Location:")) cur.set("location", value());
        else if (starts(s, "Interface:")) cur.set("model", basename(value()));
        else if (starts(line, "\t") && !starts(line, "\t\t") && s.find(':') == std::string::npos && !s.empty() &&
                 cur["state"].s() == "stopped")
            cur.set("reason", s);   // the line under a disabled printer says why
    }
    // byname: the last printer of a name wins, as in the Python dict
    auto byname = [&](const std::string &n) -> Json * {
        for (size_t i = printers.size(); i-- > 0;)
            if (printers[i]["name"].s() == n) return &printers[i];
        return nullptr;
    };
    std::string def;
    for (auto &line : lines(b.out)) {
        std::string t = after_prefix(line, "system default destination: ");
        if (!t.empty()) { def = t; continue; }
        std::string n, u;
        if (device_line(line, n, u)) {
            if (Json *p = byname(n)) p->set("uri", u);
            continue;
        }
        if (job_line(line, n))
            if (Json *p = byname(n)) p->set("jobs", (*p)["jobs"].i() + 1);
    }
    for (auto &p : printers) {
        const std::string &u = p["uri"].s();
        p.set("kind", starts(u, "usb:") ? "usb" : net_scheme(u) ? "net" : "other");
    }
    std::stable_sort(printers.begin(), printers.end(), [&](const Json &x, const Json &y) {
        return std::make_pair(x["name"].s() != def, lower(x["name"].s())) <
               std::make_pair(y["name"].s() != def, lower(y["name"].s()));
    });
    Json list = Json::arr();
    for (auto &p : printers) list.push(std::move(p));
    return Json::obj({{"cups", true}, {"printers", list}, {"default", def}, {"sane", have("scanimage")}});
}

Json set_default(const std::string &name) {
    return Json::obj({{"ok", run({"lpoptions", "-d", name}).rc == 0}});   // per user (~/.cups/lpoptions), no rights needed
}

Json clear_queue(const std::string &name) {
    Proc r = run({"cancel", "-a", name});
    return Json::obj({{"ok", r.rc == 0}, {"msg", r.err}});
}

Json test_page(const std::string &name) {
    if (!exists(TESTPAGE)) return Json::obj({{"ok", false}, {"msg", "no test page"}});
    Proc r = run({"lp", "-d", name, "-t", "DelayOS test page", TESTPAGE});
    return Json::obj({{"ok", r.rc == 0}, {"msg", r.err}});
}

Json remove(const std::string &name) { return admin({"-x", name}, {"printer-remove", name}); }

Json discover() {
    if (!have("lpinfo")) return Json::obj({{"ok", false}, {"devices", Json::arr()}});
    Proc r = run({"lpinfo", "-l", "--timeout", "6", "--include-schemes", "dnssd,ipp,ipps,usb", "-v"}, 30);
    struct Dev { std::string uri, info, make, id; };
    std::vector<Dev> devs;
    for (auto &line : lines(r.out)) {
        std::string u = after_prefix(line, "Device: uri = ");
        if (!u.empty()) { devs.push_back({u, "", "", ""}); continue; }
        if (devs.empty()) continue;
        std::string s = strip(line), k = s, v;
        auto sep = s.find(" = ");
        if (sep != std::string::npos) { k = s.substr(0, sep); v = s.substr(sep + 3); }
        if (k == "info") devs.back().info = v;
        else if (k == "make-and-model") devs.back().make = v;
        else if (k == "device-id") devs.back().id = v;
    }
    std::set<std::string> have_uris = printer_uris();
    std::vector<Json> found;
    std::set<std::pair<std::string, std::string>> seen;
    for (auto &d : devs) {
        const std::string &u = d.uri;
        if (u.find("://") == std::string::npos || have_uris.count(u)) continue;   // bare backends, added printers
        std::string label = !d.info.empty() ? d.info : !d.make.empty() ? d.make : u;
        auto key = std::make_pair(label, u.substr(0, u.find(':')));
        if (seen.count(key)) continue;
        seen.insert(key);
        std::string idu = d.id;
        for (auto &c : idu) c = (char)toupper((unsigned char)c);
        bool driverless = starts(u, "dnssd:") || starts(u, "ipp:") || starts(u, "ipps:") || contains(idu, "IPP");
        found.push_back(Json::obj({{"uri", u}, {"name", label}, {"make", d.make != "Unknown" ? d.make : ""},
                                   {"id", d.id}, {"kind", starts(u, "usb:") ? "usb" : "net"}, {"driverless", driverless}}));
    }
    std::stable_sort(found.begin(), found.end(), [](const Json &x, const Json &y) {
        return std::make_pair(!x["driverless"].b(), lower(x["name"].s())) <
               std::make_pair(!y["driverless"].b(), lower(y["name"].s()));
    });
    bool ok = r.rc == 0 || !found.empty();
    Json list = Json::arr();
    for (auto &d : found) list.push(std::move(d));
    return Json::obj({{"ok", ok}, {"devices", list}});
}

Json add(const std::string &uri, const std::string &name, const std::string &dev_id) {
    std::string pname = safe_name(name);
    auto names = printer_names();
    std::set<std::string> existing(names.begin(), names.end());
    std::string base = pname;
    for (int i = 2; existing.count(pname); ++i) pname = base + "_" + std::to_string(i);
    std::vector<std::string> models{"everywhere"};
    if (starts(uri, "usb:")) {
        std::string d = driver_for(dev_id);
        if (!d.empty()) models.insert(models.begin(), d);
    }
    std::string desc = prefix_cp(name, 120);
    Json r = Json::obj({{"ok", false}, {"msg", ""}});
    for (auto &m : models) {
        r = admin({"-p", pname, "-E", "-v", uri, "-m", m, "-D", desc}, {"printer-add", pname, uri, m, desc});
        if (r["cancelled"].b()) return r;   // password prompt closed: no second prompt for the next model
        if (r["ok"].b()) {
            if (default_printer().empty()) set_default(pname);
            return Json::obj({{"ok", true}, {"name", pname}});
        }
    }
    return Json::obj({{"ok", false}, {"msg", r["msg"].s()}, {"noDriver", true}});
}

Json scanners() {
    if (!have("scanimage")) return Json::obj({{"sane", false}, {"devices", Json::arr()}});
    Proc r = run({"scanimage", "-f", "%d\t%v %m\t%t%n"}, 30);
    Json devs = Json::arr();
    for (auto &line : lines(r.out)) {
        auto parts = split(line, '\t');
        if (parts.size() >= 2 && !parts[0].empty())
            devs.push(Json::obj({{"dev", parts[0]}, {"name", strip(parts[1])}, {"type", parts.size() > 2 ? parts[2] : ""}}));
    }
    return Json::obj({{"sane", true}, {"devices", devs}});
}

SB_FN("printers.state", [](const Json &) -> Json { return state(); });
SB_FN("printers.set_default", [](const Json &a) -> Json { return set_default(a[size_t{0}].s()); });
SB_FN("printers.clear_queue", [](const Json &a) -> Json { return clear_queue(a[size_t{0}].s()); });
SB_FN("printers.test_page", [](const Json &a) -> Json { return test_page(a[size_t{0}].s()); });
SB_FN("printers.remove", [](const Json &a) -> Json { return remove(a[size_t{0}].s()); });
SB_FN("printers.discover", [](const Json &) -> Json { return discover(); });
SB_FN("printers.add", [](const Json &a) -> Json { return add(a[size_t{0}].s(), a[1].s(), a[2].s()); });
SB_FN("printers.scanners", [](const Json &) -> Json { return scanners(); });

} // namespace ds::settings::sb::printers
