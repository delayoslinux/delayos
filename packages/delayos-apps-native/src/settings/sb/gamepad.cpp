// Game controllers through the joystick interface (/dev/input/jsN; uaccess gives the seat user read access).
// Port of apps/settings/sb/gamepad.py.
// The live test is one reader thread per opened device: start(js) opens it, poll(js) hands the page the current
// axes/buttons, stop() ends it. A reader nobody polled for 3 s stops by itself (page gone).
#include "gamepad.h"

#include <algorithm>
#include <cctype>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <linux/joystick.h>
#include <map>
#include <memory>
#include <mutex>
#include <poll.h>
#include <sys/ioctl.h>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

namespace ds::settings::sb::gamepad {
namespace {

// the values gamepad.py used; <linux/joystick.h>'s JSIOCGBTNMAP size follows KEY_MAX of the build headers
constexpr unsigned long IOC_AXES = 0x80016A11;
constexpr unsigned long IOC_BUTTONS = 0x80016A12;
constexpr unsigned long IOC_AXMAP = 0x80406A32;     // __u8[ABS_CNT = 64]
constexpr unsigned long IOC_BTNMAP = 0x84006A34;    // __u16[KEY_MAX - BTN_MISC + 1 = 512]

const std::map<int, const char *> AXES = {
    {0, "LX"}, {1, "LY"}, {2, "LT"}, {3, "RX"}, {4, "RY"}, {5, "RT"}, {6, "Throttle"}, {7, "Rudder"}, {8, "Wheel"},
    {9, "Gas"}, {10, "Brake"}, {16, "D-pad X"}, {17, "D-pad Y"}, {18, "Hat1 X"}, {19, "Hat1 Y"}};
const std::map<int, const char *> BUTTONS = {
    {0x130, "A"}, {0x131, "B"}, {0x132, "C"}, {0x133, "X"}, {0x134, "Y"}, {0x135, "Z"}, {0x136, "LB"}, {0x137, "RB"},
    {0x138, "LT"}, {0x139, "RT"}, {0x13a, "Back"}, {0x13b, "Start"}, {0x13c, "Home"}, {0x13d, "LS"}, {0x13e, "RS"},
    {0x220, "↑"}, {0x221, "↓"}, {0x222, "←"}, {0x223, "→"}, {0x120, "Trigger"}, {0x121, "Thumb"}, {0x122, "Thumb2"},
    {0x123, "Top"}, {0x124, "Top2"}, {0x125, "Pinkie"}, {0x126, "Base"}, {0x127, "Base2"}, {0x128, "Base3"},
    {0x129, "Base4"}, {0x12a, "Base5"}, {0x12b, "Base6"}, {0x2c0, "P1"}, {0x2c1, "P2"}, {0x2c2, "P3"}, {0x2c3, "P4"}};

std::string rd(const std::string &p) { return strip(read_file(p)); }

// os.path.realpath (non-strict): resolve what exists, keep the rest as written
std::string realpath_py(const std::string &p) {
    char buf[PATH_MAX];
    if (::realpath(p.c_str(), buf)) return buf;
    auto i = p.rfind('/');
    if (i == std::string::npos || p == "/") return p;
    std::string dir = i == 0 ? "/" : realpath_py(p.substr(0, i));
    std::string base = p.substr(i + 1);
    if (base.empty() || base == ".") return dir;
    if (base == "..") return dirname(dir);
    return (dir == "/" ? "" : dir) + "/" + base;
}

bool word(char c) { return isalnum((unsigned char)c) || c == '_' || (unsigned char)c >= 0x80; }
bool digits_only(const std::string &s) {
    if (s.empty()) return false;
    for (char c : s) if (c < '0' || c > '9') return false;
    return true;
}

// dict(re.findall(r"(\w+)=(\w+)", v))
std::map<std::string, std::string> kv_words(const std::string &v) {
    std::map<std::string, std::string> d;
    size_t i = 0, n = v.size();
    while (i < n) {
        if (!word(v[i])) { ++i; continue; }
        size_t j = i;
        while (j < n && word(v[j])) ++j;
        if (j + 1 < n && v[j] == '=' && word(v[j + 1])) {
            size_t k = j + 1;
            while (k < n && word(v[k])) ++k;
            d[v.substr(i, j - i)] = v.substr(j + 1, k - j - 1);
            i = k;
        } else {
            i = j;
        }
    }
    return d;
}

// the first re.findall(r"\bjs(\d+)\b", h), or ""
std::string first_js(const std::string &h) {
    for (size_t p = h.find("js"); p != std::string::npos; p = h.find("js", p + 1)) {
        if (p > 0 && word(h[p - 1])) continue;
        size_t e = p + 2;
        while (e < h.size() && h[e] >= '0' && h[e] <= '9') ++e;
        if (e == p + 2 || (e < h.size() && word(h[e]))) continue;
        return h.substr(p + 2, e - p - 2);
    }
    return "";
}

struct Battery { std::string owner; Json percent; std::string level, status; };

// Device-scope batteries (controllers, mice): the HID device dir they belong to, percent or level.
std::vector<Battery> batteries() {
    std::vector<Battery> r;
    for (auto &n : list_dir("/sys/class/power_supply")) {
        std::string ps = "/sys/class/power_supply/" + n;
        if (rd(ps + "/scope") != "Device") continue;
        std::string cap = rd(ps + "/capacity");
        Json pct = digits_only(cap) ? Json((long long)strtoll(cap.c_str(), nullptr, 10)) : Json();
        r.push_back({realpath_py(ps + "/device"), pct, rd(ps + "/capacity_level"), rd(ps + "/status")});
    }
    return r;
}

double round3(double x) {   // Python round(x, 3)
    char buf[64];
    snprintf(buf, sizeof buf, "%.3f", x);
    return strtod(buf, nullptr);
}

using Clock = std::chrono::steady_clock;

struct Reader {
    std::string js;
    std::atomic<bool> stop_flag{false}, alive{true};
    std::atomic<Clock::rep> seen{Clock::now().time_since_epoch().count()};
    std::mutex lock;   // axes, buttons, names, error
    std::vector<int> axes, buttons;
    std::vector<std::string> amap, bmap;
    std::string error;

    void touch() { seen = Clock::now().time_since_epoch().count(); }
    bool idle() const { return Clock::now() - Clock::time_point(Clock::duration(seen.load())) >= std::chrono::seconds(3); }

    void run() {
        int fd = ::open(("/dev/input/" + js).c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            std::lock_guard g(lock);
            error = "open";
            return;
        }
        unsigned char na = 0, nb = 0;
        uint8_t am[64] = {};
        uint16_t bm[512] = {};
        if (ioctl(fd, IOC_AXES, &na) < 0 || ioctl(fd, IOC_BUTTONS, &nb) < 0 || ioctl(fd, IOC_AXMAP, am) < 0 ||
            ioctl(fd, IOC_BTNMAP, bm) < 0) {
            na = nb = 0;
        } else {
            std::vector<std::string> an, bn;
            for (int i = 0; i < na && i < 64; ++i) {
                auto it = AXES.find(am[i]);
                an.push_back(it != AXES.end() ? it->second : fmt("Axis %d", i));
            }
            for (int i = 0; i < nb; ++i) {
                auto it = BUTTONS.find(bm[i]);
                bn.push_back(it != BUTTONS.end() ? it->second : fmt("#%d", i + 1));
            }
            std::lock_guard g(lock);
            amap = std::move(an);
            bmap = std::move(bn);
        }
        {
            std::lock_guard g(lock);
            axes.assign(na, 0);
            buttons.assign(nb, 0);
        }
        char buf[8 * 64];
        while (!stop_flag && !idle()) {
            pollfd p{fd, POLLIN, 0};
            if (::poll(&p, 1, 250) <= 0) continue;
            ssize_t got = ::read(fd, buf, sizeof buf);
            if (got < 0) {
                if (errno == EAGAIN || errno == EINTR) continue;
                std::lock_guard g(lock);
                error = "gone";
                break;
            }
            std::lock_guard g(lock);
            for (ssize_t off = 0; off + 8 <= got; off += 8) {
                js_event ev;
                memcpy(&ev, buf + off, sizeof ev);
                int typ = ev.type & 0x7F;          // drop JS_EVENT_INIT
                size_t num = ev.number;
                if (typ == JS_EVENT_BUTTON) {
                    if (num >= buttons.size()) buttons.resize(num + 1, 0);
                    buttons[num] = ev.value ? 1 : 0;
                } else if (typ == JS_EVENT_AXIS) {
                    if (num >= axes.size()) axes.resize(num + 1, 0);
                    axes[num] = ev.value;
                }
            }
        }
        ::close(fd);
    }
};

std::map<std::string, std::shared_ptr<Reader>> readers;
std::mutex rlock;

} // namespace

Json devices() {
    std::vector<Json> pads;
    auto bats = batteries();
    std::map<std::string, std::string> blk;
    std::map<std::string, std::string> ids;   // the I: line
    bool has_i = false;
    auto all = lines(rd("/proc/bus/input/devices"));
    all.push_back("");
    for (auto &line : all) {
        if (!strip(line).empty()) {
            auto sep = line.find(": ");
            std::string k = line.substr(0, sep), v = sep == std::string::npos ? "" : line.substr(sep + 2);
            if (k == "I") { ids = kv_words(v); has_i = true; }
            else if (k == "N") blk[k] = v;
            else blk[k] += v;
            continue;
        }
        std::string js = first_js(blk["H"]);
        if (!js.empty()) {
            std::string name = strip(blk["N"]);
            if (name.size() >= 7 && starts(name, "Name=\"") && name.back() == '"') name = name.substr(6, name.size() - 7);
            // a virtual pointer or a mouse with extra axes also gets a js node (VMware DnD UInput pointer): no controller
            std::string ln = lower(name);
            bool skip = false;
            for (const char *w : {"pointer", "mouse", "keyboard", "touchpad", "trackpoint"})
                if (contains(ln, w)) skip = true;
            if (!skip) {
                auto get = [&](const char *k) { auto it = ids.find(k); return has_i && it != ids.end() ? it->second : ""; };
                std::string bus = get("Bus");
                std::string s = strip(blk["S"]);
                if (starts(s, "Sysfs=")) s = s.substr(6);
                std::string sysfs = realpath_py("/sys" + s);
                Json bat;
                for (auto &b : bats)
                    if (starts(sysfs, b.owner + "/")) {
                        bat = Json::obj({{"percent", b.percent}, {"level", b.level}, {"charging", b.status == "Charging"}});
                        break;
                    }
                pads.push_back(Json::obj({{"js", "js" + js}, {"name", name.empty() ? "js" + js : name},
                                          {"bus", bus == "0003" ? "usb" : bus == "0005" ? "bluetooth" : "other"},
                                          {"id", get("Vendor") + ":" + get("Product")}, {"battery", bat}}));
            }
        }
        blk.clear();
        ids.clear();
        has_i = false;
    }
    std::stable_sort(pads.begin(), pads.end(), [](const Json &a, const Json &b) {
        return strtoll(a["js"].s().c_str() + 2, nullptr, 10) < strtoll(b["js"].s().c_str() + 2, nullptr, 10);
    });
    Json res = Json::arr();
    for (auto &p : pads) res.push(std::move(p));
    return res;
}

Json start(const std::string &js) {
    if (js.size() < 3 || !starts(js, "js") || !digits_only(js.substr(2))) return Json::obj({{"ok", false}});
    std::lock_guard g(rlock);
    for (auto it = readers.begin(); it != readers.end();) {   // one live test at a time
        if (it->first != js) { it->second->stop_flag = true; it = readers.erase(it); }
        else ++it;
    }
    auto &r = readers[js];
    if (!r || !r->alive) {
        r = std::make_shared<Reader>();
        r->js = js;
        // the thread owns a reference: it outlives its map entry after stop() and ends by itself
        std::thread([self = r] { self->run(); self->alive = false; }).detach();
    }
    r->touch();
    return Json::obj({{"ok", true}});
}

Json poll(const std::string &js) {
    std::shared_ptr<Reader> r;
    {
        std::lock_guard g(rlock);
        auto it = readers.find(js);
        if (it != readers.end()) r = it->second;
    }
    if (!r) return Json::obj({{"running", false}});
    r->touch();
    std::lock_guard g(r->lock);
    Json axes = Json::arr(), buttons = Json::arr();
    for (int a : r->axes) axes.push(round3(a / 32767.0));
    for (int b : r->buttons) buttons.push(b);
    return Json::obj({{"running", r->alive.load()}, {"error", r->error}, {"axes", axes}, {"buttons", buttons},
                      {"axisNames", Json::strs(r->amap)}, {"buttonNames", Json::strs(r->bmap)}});
}

Json stop() {
    std::lock_guard g(rlock);
    for (auto &[k, r] : readers) r->stop_flag = true;
    readers.clear();
    return Json::obj({{"ok", true}});
}

SB_FN("gamepad.devices", [](const Json &) -> Json { return devices(); });
SB_FN("gamepad.start", [](const Json &a) -> Json { return start(a[size_t{0}].s()); });
SB_FN("gamepad.poll", [](const Json &a) -> Json { return poll(a[size_t{0}].s()); });
SB_FN("gamepad.stop", [](const Json &) -> Json { return stop(); });

} // namespace ds::settings::sb::gamepad
