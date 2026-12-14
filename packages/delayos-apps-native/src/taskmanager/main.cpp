// 하는 일: 작업 관리자(org.delayos.TaskManager)의 C++ 판 창이에요. 프로세스·성능·앱 기록·시작 앱·사용자·세부 정보·서비스·설정
//          페이지, 검색, 작업 끝내기·효율성 모드·새 작업 실행. 창이 보일 때만 새로 고쳐요(최소화·다른 데스크톱이면 멈춰요).
//          어떤 프로세스가 '앱'인지는 KWin 스크립트가 D-Bus 로 알려 줘요(org.delayos.TaskManager /windows).
// 부르는 곳: /usr/bin/delay-taskmanager 가 /usr/lib/delayos/delay-taskmanager-native 를 실행해요 (DELAY_APPS_PY=1 이면 파이썬/QML 판).
#include <signal.h>
#include <sys/resource.h>
#include <unistd.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <unordered_map>
#include "../common/syskit.h"
#include "../common/uikit.h"
#include "backend.h"
#include "core/dbus.h"
#include "core/loop.h"
#include "ui/app.h"
#include "ui/controls.h"
#include "ui/edit.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "wl/wl.h"

using namespace ds;
using namespace ds::ui;
using sk::tr;
using tmgr::fmt;

namespace {
const char *APP_ID = "org.delayos.TaskManager";
Window *g_win = nullptr;
const theme::T &th() { return theme::get(); }
Color with_a(Color c, float a) { c.a = uint8_t(std::clamp(a, 0.f, 1.f) * 255); return c; }
const Color TEMP_LINE = Color::rgb(0xE8743B);
std::string rep1(std::string s, const std::string &v) { if (auto k = s.find("%d"); k != std::string::npos) s.replace(k, 2, v); else if (auto k2 = s.find("%1"); k2 != std::string::npos) s.replace(k2, 2, v); return s; }

// ---------------------------------------------------------------- text drawing with a layout cache
struct TCache {
    std::unordered_map<std::string, TextLayout> m;
    const TextLayout &get(const std::string &s, float size, Weight w, float sc, float maxw = 0) {
        std::string k = s;
        k += '\x1f';
        k += std::to_string(int(size * 10)) + ':' + std::to_string(int(w)) + ':' + std::to_string(int(sc * 100)) + ':' + std::to_string(int(maxw));
        auto it = m.find(k);
        if (it != m.end()) return it->second;
        if (m.size() > 6000) m.clear();
        TextLayout &l = m[k];
        l.set(s, size, w, sc, maxw);
        return l;
    }
} g_tc;
// draws s with its vertical centre at cy; align 0 left at x, 1 right edge at x, 2 centred on x. Returns the width.
float txt(Canvas &c, const std::string &s, float size, Weight w, float x, float cy, Color col, float maxw = 0, int align = 0) {
    if (s.empty()) return 0;
    const TextLayout &l = g_tc.get(s, size, w, c.scale(), std::max(0.f, maxw));
    float tx = align == 1 ? x - l.width() : align == 2 ? x - l.width() / 2 : x;
    c.text(l, std::round(tx), std::round(cy - l.height() / 2 + l.ascent()), col);
    return l.width();
}
float txt_w(const std::string &s, float size, Weight w, float sc) { return s.empty() ? 0 : g_tc.get(s, size, w, sc).width(); }
float txt_h(float size, Weight w, float sc) { return g_tc.get("Ag가", size, w, sc).height(); }

// ---------------------------------------------------------------- the backend (GUI thread)
struct Row {
    std::string key, kind, name, icon, status, cpu, mem, disk, net, user, cmd;
    int depth = 0, pid = 0, threads = 0;
    bool expanded = false;
    double c = 0, m = 0, d = 0, n = 0;
    float hcpu = 0, hmem = 0, hdisk = 0;
    std::vector<int> pids;
    std::string role(const std::string &r) const {
        if (r == "status") return status;
        if (r == "cpu") return cpu;
        if (r == "mem") return mem;
        if (r == "disk") return disk;
        if (r == "net") return net;
        if (r == "user") return user;
        if (r == "cmd") return cmd;
        if (r == "pid") return pid ? std::to_string(pid) : "";
        if (r == "threads") return std::to_string(threads);
        return {};
    }
    float heat(const std::string &h) const { return h == "hcpu" ? hcpu : h == "hmem" ? hmem : h == "hdisk" ? hdisk : 0; }
};
struct App { std::string id, name, icon; };

struct Backend {
    tmgr::Sampler smp;          // worker thread only
    tmgr::Perf perf;            // worker thread only
    std::vector<tmgr::Proc> procs;
    tmgr::Totals totals;
    std::vector<tmgr::PerfItem> items;
    std::string page = "processes", start_page = "processes", filter, sort = "name", perf_cur = "cpu";
    bool desc = false;
    std::set<std::string> expanded;
    std::set<int> efficiency;
    std::vector<Row> rows;
    std::unordered_map<std::string, std::vector<int>> row_pids;
    struct Win { std::string wid; int pid; std::string rclass; };
    std::vector<Win> windows;
    // .desktop index
    bool db_ready = false, db_loading = false;
    std::map<std::string, App> by_wmclass, by_exec;
    std::map<std::string, std::pair<bool, App>> wcache;
    int interval = 1000;
    int timer = -1, soon = -1;
    bool busy = false, closing = false, have = false, active = false, hidden = false, stale = false, painted = true;
    double last_update = 0;
    bool kwin_loaded = false;
    std::function<void()> rows_changed, totals_changed, perf_changed;

    static double now() { return double(Loop::now_us()) / 1e6; }
    std::string conf() const { return sk::config_home() + "/delayos-taskmanager.json"; }
    void load_conf() {
        interval = sk::strip(sk::read_file("/run/delay/hwtier")) == "potato" ? 2000 : 1000;
        bool ok = false;
        sk::Json j = sk::Json::parse(sk::read_file(conf()), &ok);
        if (ok && j.is_obj()) {
            if (j["interval"].is_num()) interval = int(j["interval"].i());
            if (j["startPage"].is_str()) start_page = j["startPage"].s();
        }
    }
    void save_conf() { sk::write_file(conf(), sk::Json::obj({{"interval", interval}, {"startPage", start_page}}).dump()); }

    bool live() const { return page == "processes" || page == "performance" || page == "details" || page == "users" || page == "apphistory"; }
    void update_active() {
        bool on = g_win && g_win->visible() && !hidden && live();
        if (on == active) return;
        active = on;
        if (on) { tick(); arm(); }
        else if (timer >= 0) { Loop::get().cancel(timer); timer = -1; }
    }
    void arm() {
        if (timer >= 0) Loop::get().cancel(timer);
        timer = -1;
        if (!active || interval <= 0) return;
        timer = Loop::get().after(interval, [this] {
            timer = -1;
            // no frame since the last refresh for a while: the window is minimised or on another desktop -> stop
            if (!painted && now() - last_update > 1.5) { hidden = true; update_active(); return; }
            tick();
            arm();
        });
    }
    void set_interval(int v) {
        interval = v;
        save_conf();
        arm();
    }
    void exposed_again() {                     // a frame was drawn while hidden
        if (!hidden) return;
        hidden = false;
        if (stale) { stale = false; rebuild(); }
        update_active();
    }

    // ---- sampling: one sweep at a time on a worker thread; the result is grouped here
    void tick() {
        if (busy || closing) return;
        busy = true;
        struct Res { std::vector<tmgr::Proc> procs; tmgr::Totals tot; std::vector<tmgr::PerfItem> items; bool perf = false; };
        auto res = std::make_shared<Res>();
        std::string pg = page;
        bool split = !perf.built && pg != "performance";     // first sweep: the list first, the 성능 data after it
        bool load_db = !db_ready && !db_loading;
        if (load_db) db_loading = true;
        sk::work::run([this, res, pg, split] {
            res->procs = smp.sweep(res->tot);
            if (!split) {
                bool full = pg == "performance" || !perf.built;
                res->items = perf.build(smp, res->procs, res->tot, pg == "performance");
                res->perf = full;
            }
        }, [this, res, split, load_db] {
            ingest(res->procs, res->tot);
            if (res->perf) { items = std::move(res->items); if (perf_changed) perf_changed(); }
            auto after = [this, load_db] {
                busy = false;
                if (load_db) load_desktop_db();
            };
            if (split) {
                auto late = std::make_shared<std::vector<tmgr::PerfItem>>();
                auto pr = std::make_shared<std::vector<tmgr::Proc>>(procs);
                tmgr::Totals tt = totals;
                sk::work::run([this, late, pr, tt] { *late = perf.build(smp, *pr, tt, true); },
                              [this, late, after] { if (!closing) { items = std::move(*late); if (perf_changed) perf_changed(); } after(); });
            } else after();
        });
    }
    void ingest(std::vector<tmgr::Proc> &p, const tmgr::Totals &t) {
        procs = std::move(p);
        totals = t;
        have = true;
        if (!efficiency.empty()) {             // a pid that ended is no longer in 효율성 모드
            std::set<int> alive;
            for (auto &x : procs) if (efficiency.count(x.pid)) alive.insert(x.pid);
            efficiency = std::move(alive);
        }
        painted = false;
        last_update = now();
        if (totals_changed) totals_changed();
        rebuild();
    }
    void load_desktop_db() {
        auto bw = std::make_shared<std::map<std::string, App>>(), be = std::make_shared<std::map<std::string, App>>();
        sk::work::run([bw, be] {
            std::set<std::string> seen;
            for (auto &d : sk::desktop_dirs()) {
                for (auto &fn : sk::list_dir(d)) {
                    if (!sk::ends(fn, ".desktop") || !seen.insert(fn).second) continue;
                    sk::Entry e;
                    if (!sk::parse_desktop(d + "/" + fn, e) || sk::eget(e, "Type", "Application") != "Application") continue;
                    App a{fn.substr(0, fn.size() - 8), sk::name_of(e), sk::eget(e, "Icon")};
                    std::string wm = sk::eget(e, "StartupWMClass");
                    // M14: a desktop id wins over another entry's StartupWMClass alias (org.delayos.Settings is Settings,
                    // not the About entry that opens a Settings page with the same window class)
                    if (!wm.empty() && sk::lower(wm) != sk::lower(a.id)) bw->emplace(sk::lower(wm), a);
                    (*bw)[sk::lower(a.id)] = a;
                    std::string b = sk::exec_base(e);
                    if (!b.empty() && sk::eget(e, "NoDisplay", "false") != "true") be->emplace(sk::lower(b), a);
                }
            }
        }, [this, bw, be] {
            by_wmclass = std::move(*bw);
            by_exec = std::move(*be);
            db_ready = true;
            db_loading = false;
            schedule();
        });
    }
    const App *for_window(const std::string &rc0) {
        auto c = wcache.find(rc0);
        if (c != wcache.end()) return c->second.first ? &c->second.second : nullptr;
        std::string rc = sk::lower(rc0);
        const App *hit = nullptr;
        if (!rc.empty()) {
            if (auto it = by_wmclass.find(rc); it != by_wmclass.end()) hit = &it->second;
            else {
                for (auto &[k, a] : by_wmclass) if (sk::ends(k, "." + rc) || sk::ends(rc, "." + k)) { hit = &a; break; }
                if (!hit) if (auto it2 = by_exec.find(rc); it2 != by_exec.end()) hit = &it2->second;
            }
        }
        wcache[rc0] = {hit != nullptr, hit ? *hit : App{}};
        return hit;
    }
    void schedule() {                           // window list changed: rebuild once (or when shown again)
        if (hidden) { stale = true; return; }
        if (soon >= 0) return;
        soon = Loop::get().after(40, [this] { soon = -1; rebuild(); });
    }
    void set_page(const std::string &p) {
        page = p;
        rebuild();
        update_active();
        if (p == "performance" && active) tick();    // its graphs now, not at the next interval
    }
    void set_filter(const std::string &f) { filter = sk::lower(sk::strip(f)); rebuild(); }
    void sort_by(const std::string &col) {
        if (sort == col) desc = !desc;
        else { sort = col; desc = col != "name"; }
        rebuild();
    }
    void toggle(const std::string &key) {
        if (expanded.count(key)) expanded.erase(key); else expanded.insert(key);
        rebuild();
    }

    // ---- rows
    Row make(const std::string &key, const std::string &kind, int depth, const std::string &name, const std::string &icon,
             const std::vector<const tmgr::Proc *> &ps, bool exp = false, std::string status = {}, const std::string &fallback = {}) {
        Row r;
        r.key = key; r.kind = kind; r.depth = depth; r.name = name; r.icon = icon; r.expanded = exp;
        for (auto *p : ps) {
            r.c += p->cpu; r.m += p->mem; r.d += p->disk; r.threads += p->threads;
            if (auto it = smp.pnet.find(p->pid); it != smp.pnet.end()) r.n += it->second;   // read on the GUI thread between sweeps
            r.pids.push_back(p->pid);
        }
        if (status.empty() && !ps.empty()) {
            bool all_eff = !efficiency.empty(), any_eff = false, all_stop = true;
            for (auto *p : ps) {
                bool e = efficiency.count(p->pid) > 0;
                if (!e && p->nice < 19) all_eff = false;
                if (e) any_eff = true;
                if (p->status != "stopped") all_stop = false;
            }
            if (all_eff && any_eff) status = tr("효율성 모드");
            else if (all_stop) status = tr("일시 중단됨");
        }
        r.status = status.empty() ? fallback : status;
        bool one = ps.size() == 1;
        r.cpu = r.c >= 0.05 ? fmt("%.1f%%", r.c) : "0%";
        r.mem = tmgr::fmt_mem(r.m);
        r.disk = tmgr::fmt_rate(r.d);
        r.net = r.n >= 125 ? tmgr::fmt_bps(r.n * 8) : "0 Mbps";
        r.pid = one ? ps[0]->pid : 0;
        r.user = ps.empty() ? "" : ps[0]->user;
        r.cmd = one ? ps[0]->cmd : "";
        r.hcpu = float(std::round(std::min(1.0, r.c / 30.0) * 100) / 100);
        r.hmem = float(std::round(std::min(1.0, r.m / 1073741824.0) * 100) / 100);
        r.hdisk = float(std::round(std::min(1.0, r.d / (20 * 1048576.0)) * 100) / 100);
        return r;
    }
    bool row_less(const Row &a, const Row &b) const {
        if (sort == "name") { std::string x = sk::lower(a.name), y = sk::lower(b.name); return desc ? y < x : x < y; }
        double x = sort == "cpu" ? a.c : sort == "mem" ? a.m : sort == "disk" ? a.d : a.n;
        double y = sort == "cpu" ? b.c : sort == "mem" ? b.m : sort == "disk" ? b.d : b.n;
        return desc ? y < x : x < y;
    }
    struct Root { const App *app; std::string rclass; };
    std::vector<std::pair<int, Root>> app_roots() {
        std::vector<std::pair<int, Root>> roots;
        if (windows.empty() || !db_ready) return roots;
        std::set<int> seen;
        for (auto &w : windows) {
            if (w.pid <= 0 || !seen.insert(w.pid).second) continue;
            roots.push_back({w.pid, {for_window(w.rclass), w.rclass}});
        }
        return roots;
    }
    void rebuild() {
        if (!have) return;
        std::vector<Row> out;
        if (page == "processes") build_processes(out);
        else if (page == "details") build_details(out);
        else if (page == "users") build_users(out);
        else if (page == "apphistory") build_apphistory(out);
        else return;
        rows = std::move(out);
        row_pids.clear();
        for (auto &r : rows) row_pids[r.key] = r.pids;
        if (rows_changed) rows_changed();
    }
    bool match(const std::string &name, const std::vector<const tmgr::Proc *> &ps) const {
        if (filter.empty() || sk::lower(name).find(filter) != std::string::npos) return true;
        for (auto *p : ps) if (std::to_string(p->pid).find(filter) != std::string::npos || sk::lower(p->name).find(filter) != std::string::npos) return true;
        return false;
    }
    void build_processes(std::vector<Row> &out) {
        std::unordered_map<int, const tmgr::Proc *> byp;
        std::unordered_map<int, std::vector<const tmgr::Proc *>> children;
        for (auto &p : procs) { byp[p.pid] = &p; children[p.ppid].push_back(&p); }
        auto roots = app_roots();
        std::set<int> claimed;
        struct G { std::string name, icon; std::vector<const tmgr::Proc *> ps; };
        std::vector<std::string> gorder;
        std::map<std::string, G> groups;
        for (auto &[pid, rt] : roots) {
            auto bp = byp.find(pid);
            if (bp == byp.end()) continue;
            std::string gid = rt.app ? rt.app->id : !rt.rclass.empty() ? rt.rclass : std::to_string(pid);
            std::string name = rt.app ? rt.app->name : !rt.rclass.empty() ? rt.rclass : bp->second->name;
            if (!groups.count(gid)) { gorder.push_back(gid); groups[gid] = {name, rt.app ? rt.app->icon : "", {}}; }
            G &g = groups[gid];
            std::vector<const tmgr::Proc *> stack{bp->second};
            while (!stack.empty()) {
                const tmgr::Proc *q = stack.back();
                stack.pop_back();
                if (!claimed.insert(q->pid).second) continue;
                g.ps.push_back(q);
                auto ch = children.find(q->pid);
                if (ch != children.end()) stack.insert(stack.end(), ch->second.begin(), ch->second.end());
            }
        }
        using Item = std::pair<Row, std::vector<Row>>;
        std::vector<Item> apps, bg;
        for (auto &gid : gorder) {
            G &g = groups[gid];
            if (!match(g.name, g.ps)) continue;
            std::string key = "app:" + gid;
            size_t n = g.ps.size();
            bool exp = expanded.count(key) > 0;
            Item it{make(key, n > 1 ? "group" : "proc", 0, g.name + (n > 1 ? fmt(" (%zu)", n) : ""), g.icon, g.ps, exp), {}};
            if (exp && n > 1) for (auto *p : g.ps) it.second.push_back(make("p:" + std::to_string(p->pid), "proc", 1, p->name, g.icon, {p}));
            apps.push_back(std::move(it));
        }
        std::vector<std::string> border;
        std::map<std::string, std::vector<const tmgr::Proc *>> byname;
        for (auto &p : procs) {
            if (claimed.count(p.pid)) continue;
            auto &v = byname[p.name];
            if (v.empty()) border.push_back(p.name);
            v.push_back(&p);
        }
        for (auto &name : border) {
            auto &ps = byname[name];
            if (!match(name, ps)) continue;
            std::string key = "bg:" + name;
            bool exp = expanded.count(key) > 0;
            size_t n = ps.size();
            Item it{make(key, n > 1 ? "group" : "proc", 0, name + (n > 1 ? fmt(" (%zu)", n) : ""), "", ps, exp), {}};
            if (exp && n > 1) for (auto *p : ps) it.second.push_back(make("p:" + std::to_string(p->pid), "proc", 1, p->name + "  ·  " + std::to_string(p->pid), "", {p}));
            bg.push_back(std::move(it));
        }
        auto cmp = [this](const Item &a, const Item &b) { return row_less(a.first, b.first); };
        std::stable_sort(apps.begin(), apps.end(), cmp);
        std::stable_sort(bg.begin(), bg.end(), cmp);
        auto header = [&](const std::string &key, const std::string &label, size_t n) {
            Row h;
            h.key = key; h.kind = "header"; h.name = rep1(tr(label), std::to_string(n)); h.expanded = !expanded.count(key);
            out.push_back(h);
        };
        if (!apps.empty()) {
            header("h:apps", "앱 (%d)", apps.size());
            if (!expanded.count("h:apps")) for (auto &[r, kids] : apps) { out.push_back(r); out.insert(out.end(), kids.begin(), kids.end()); }
        }
        header("h:bg", "백그라운드 프로세스 (%d)", bg.size());
        if (!expanded.count("h:bg")) for (auto &[r, kids] : bg) { out.push_back(r); out.insert(out.end(), kids.begin(), kids.end()); }
    }
    void build_details(std::vector<Row> &out) {
        for (auto &p : procs) {
            if (!filter.empty() && sk::lower(p.name).find(filter) == std::string::npos && std::to_string(p.pid).find(filter) == std::string::npos) continue;
            const std::string &s = p.status;
            std::string fb = s == "running" || s == "sleeping" || s == "idle" ? tr("실행 중") : s == "disk-sleep" ? tr("대기 중")
                           : s == "stopped" ? tr("일시 중단됨") : s == "zombie" ? tr("좀비") : s;
            out.push_back(make("p:" + std::to_string(p.pid), "proc", 0, p.name, "", {&p}, false, "", fb));
        }
        std::stable_sort(out.begin(), out.end(), [this](const Row &a, const Row &b) { return row_less(a, b); });
    }
    void build_users(std::vector<Row> &out) {
        std::map<std::string, std::vector<const tmgr::Proc *>> users;
        for (auto &p : procs) users[p.user.empty() ? "?" : p.user].push_back(&p);
        for (auto &[u, ps] : users) out.push_back(make("u:" + u, "proc", 0, u, "user", ps, false, (ps.size() == 1 ? tr("1개 프로세스") : rep1(tr("%d개 프로세스"), std::to_string(ps.size())))));
    }
    void build_apphistory(std::vector<Row> &out) {
        std::unordered_map<int, const tmgr::Proc *> byp;
        for (auto &p : procs) byp[p.pid] = &p;
        for (auto &[pid, rt] : app_roots()) {
            auto it = byp.find(pid);
            if (it == byp.end()) continue;
            long long t = (long long)it->second->cputime;
            out.push_back(make("ah:" + std::to_string(pid), "proc", 0, rt.app ? rt.app->name : rt.rclass, rt.app ? rt.app->icon : "", {it->second}, false,
                               fmt("%lld:%02lld:%02lld", t / 3600, t % 3600 / 60, t % 60)));
        }
        std::stable_sort(out.begin(), out.end(), [](const Row &a, const Row &b) { return sk::lower(a.name) < sk::lower(b.name); });
    }

    // ---- actions
    std::vector<int> pids_of(const std::string &key) { auto it = row_pids.find(key); return it == row_pids.end() ? std::vector<int>() : it->second; }
    bool end_task(const std::string &key) {
        auto pids = pids_of(key);
        std::vector<std::pair<int, std::string>> sent;
        for (int pid : pids) {
            std::string st = tmgr::starttime(pid);
            if (kill(pid, SIGTERM) == 0) { kill(pid, SIGCONT); sent.push_back({pid, st}); }   // a stopped process gets the SIGTERM once it runs
        }
        if (sent.empty() && !pids.empty() && g_win) g_win->toast(tr("작업을 끝내지 못했어요. 권한이 없는 프로세스예요."));
        Loop::get().after(400, [this] { tick(); });
        if (!sent.empty())       // like Windows: a hung app that ignores SIGTERM is killed after 3 s (same start time = same process)
            Loop::get().after(3000, [this, sent] {
                bool hit = false;
                for (auto &[pid, st] : sent) if (!st.empty() && tmgr::starttime(pid) == st && kill(pid, SIGKILL) == 0) hit = true;
                if (hit) Loop::get().after(300, [this] { tick(); });
            });
        return !sent.empty();
    }
    bool is_efficient(const std::string &key) {
        auto pids = pids_of(key);
        return !pids.empty() && std::all_of(pids.begin(), pids.end(), [this](int p) { return efficiency.count(p) > 0; });
    }
    bool toggle_efficiency(const std::string &key) {
        auto pids = pids_of(key);
        if (pids.empty()) return false;
        bool on = !is_efficient(key);
        for (int pid : pids) {
            if (on) {
                if (setpriority(PRIO_PROCESS, id_t(pid), 19) == 0) { tmgr::ioprio_idle(pid); efficiency.insert(pid); }
            } else {
                setpriority(PRIO_PROCESS, id_t(pid), 0);     // raising needs root: the process stays calm then
                efficiency.erase(pid);
            }
        }
        rebuild();
        return on;
    }
};
Backend g;

// ---------------------------------------------------------------- KWin window tracking (D-Bus)
const char *KWIN_SCRIPT = R"JS(
function rep(w) {
    if (!w || !w.normalWindow || w.skipTaskbar) return;
    callDBus("org.delayos.TaskManager", "/windows", "org.delayos.TaskManager", "windowAdded",
             w.pid, String(w.resourceClass), String(w.caption), String(w.internalId));
}
for (const w of workspace.windowList()) rep(w);
workspace.windowAdded.connect(rep);
workspace.windowRemoved.connect(function (w) {
    callDBus("org.delayos.TaskManager", "/windows", "org.delayos.TaskManager", "windowRemoved", String(w.internalId));
});
)JS";

int on_windows_msg(sd_bus_message *m, void *, sd_bus_error *) {
    const char *iface = sd_bus_message_get_interface(m), *mem = sd_bus_message_get_member(m);
    if (!iface || !mem || strcmp(iface, "org.delayos.TaskManager") != 0) return 0;
    if (!strcmp(mem, "windowAdded")) {
        const char *sig = sd_bus_message_get_signature(m, 1);
        long long pid = 0;
        // the pid's D-Bus type depends on how KWin's script engine converted the number
        switch (sig ? sig[0] : 0) {
        case 'i': { int32_t v; sd_bus_message_read_basic(m, 'i', &v); pid = v; break; }
        case 'u': { uint32_t v; sd_bus_message_read_basic(m, 'u', &v); pid = v; break; }
        case 'x': { int64_t v; sd_bus_message_read_basic(m, 'x', &v); pid = v; break; }
        case 't': { uint64_t v; sd_bus_message_read_basic(m, 't', &v); pid = (long long)v; break; }
        case 'd': { double v; sd_bus_message_read_basic(m, 'd', &v); pid = (long long)v; break; }
        default: return sd_bus_reply_method_return(m, "");
        }
        const char *rc = nullptr, *cap = nullptr, *wid = nullptr;
        if (sd_bus_message_read(m, "sss", &rc, &cap, &wid) >= 0 && wid) {
            auto it = std::find_if(g.windows.begin(), g.windows.end(), [&](const Backend::Win &w) { return w.wid == wid; });
            if (it != g.windows.end()) { it->pid = int(pid); it->rclass = rc ? rc : ""; }
            else g.windows.push_back({wid, int(pid), rc ? rc : ""});
            g.schedule();
        }
        return sd_bus_reply_method_return(m, "");
    }
    if (!strcmp(mem, "windowRemoved")) {
        const char *wid = nullptr;
        if (sd_bus_message_read(m, "s", &wid) >= 0 && wid) {
            g.windows.erase(std::remove_if(g.windows.begin(), g.windows.end(), [&](const Backend::Win &w) { return w.wid == wid; }), g.windows.end());
            g.schedule();
        }
        return sd_bus_reply_method_return(m, "");
    }
    return 0;
}
// KWin reads a script file on a worker thread after "run" returns, so the file stays (like the Python version) and
// is removed when the window closes; bus::kwin_script unlinks it at once.
std::string kwin_path() { const char *rt = getenv("XDG_RUNTIME_DIR"); return std::string(rt && *rt ? rt : "/tmp") + "/delay-taskmanager-kwin.js"; }
void load_kwin_script() {
    sd_bus *b = bus::session();
    if (!b || !sk::write_file(kwin_path(), KWIN_SCRIPT)) return;
    sd_bus_call_method_async(b, nullptr, "org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting", "unloadScript", [](sd_bus_message *, void *, sd_bus_error *) -> int {
        std::string p = kwin_path();
        sd_bus_call_method_async(bus::session(), nullptr, "org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting", "loadScript", [](sd_bus_message *m, void *, sd_bus_error *) -> int {
            int32_t id = -1;
            if (sd_bus_message_is_method_error(m, nullptr) || sd_bus_message_read(m, "i", &id) < 0 || id < 0) return 0;
            std::string path = "/Scripting/Script" + std::to_string(id);
            g.kwin_loaded = true;
            sd_bus_call_method_async(bus::session(), nullptr, "org.kde.KWin", path.c_str(), "org.kde.kwin.Script", "run", nullptr, nullptr, "");
            return 0;
        }, nullptr, "ss", p.c_str(), "delay-taskmanager");
        return 0;
    }, nullptr, "s", "delay-taskmanager");
}
void start_window_tracking() {
    static bool asked = false;
    if (asked) return;
    asked = true;
    sd_bus *bus = bus::session();
    if (!bus) return;
    if (sd_bus_add_object(bus, nullptr, "/windows", on_windows_msg, nullptr) < 0) return;
    sd_bus_request_name_async(bus, nullptr, "org.delayos.TaskManager", 0, [](sd_bus_message *m, void *, sd_bus_error *) -> int {
        if (sd_bus_message_is_method_error(m, nullptr)) return 0;          // the name is taken: no tracking
        load_kwin_script();
        return 0;
    }, nullptr);
}

// ---------------------------------------------------------------- graph (Graph.qml)
void draw_graph(Canvas &c, const Rect &r, const std::vector<float> &v, float maxv, Color line, bool grid,
                const std::vector<float> &v2 = {}, float max2 = 100, Color line2 = TEMP_LINE) {
    float w = r.w, h = r.h;
    c.push_clip(r);
    if (grid) {
        Color gc = th().dark ? Color::white(.06f) : Color::black(.06f);
        for (int i = 1; i < 10; i++) c.fill({r.x + std::round(w * i / 10), r.y, 1, h}, gc);
        for (int j = 1; j < 10; j++) c.fill({r.x, r.y + std::round(h * j / 10), w, 1}, gc);
    }
    auto series = [&](const std::vector<float> &s, float mx, Color col, bool fill, bool clamp0) {
        if (s.size() < 2) return;
        size_t i0 = 0;
        while (i0 < s.size() && std::isnan(s[i0])) i0++;
        if (s.size() - i0 < 2) return;
        if (mx <= 0) { mx = 1; for (size_t i = i0; i < s.size(); i++) mx = std::max(mx, s[i] * 1.15f); }
        float step = w / float(s.size() - 1);
        std::vector<Pt> pts;
        for (size_t i = i0; i < s.size(); i++) {
            float f = std::min(1.f, s[i] / mx);
            if (clamp0) f = std::max(0.f, f);
            pts.push_back({r.x + float(i) * step, r.y + h - f * (h - 2) - 1});
        }
        if (fill) {
            std::vector<Pt> poly;
            poly.push_back({r.x + float(i0) * step, r.y + h});
            poly.insert(poly.end(), pts.begin(), pts.end());
            poly.push_back({r.x + w, r.y + h});
            c.polygon(poly, with_a(col, .22f));
        }
        c.stroke(pts, 1.5f, col);
    };
    series(v, maxv, line, true, false);
    series(v2, max2 > 0 ? max2 : 100, line2, false, true);
    c.pop_clip();
}

// ---------------------------------------------------------------- the process table (ProcTable.qml)
struct Col { std::string title, role; float w = 0; bool right = false; std::string heat, sort; };

class TList : public ListView {
public:
    std::function<void(int)> toggle_at;
    std::function<void()> del, menu_key;
    std::vector<Row> *rows = nullptr;
    float name_w = 120;
    void restore(int i) {
        sel_resize();
        std::fill(sel_.begin(), sel_.end(), 0);
        cur_ = i;
        anchor_ = i;
        if (i >= 0 && i < int(sel_.size())) sel_[size_t(i)] = 1;
    }
    bool header(int i) const { return rows && i >= 0 && i < int(rows->size()) && (*rows)[size_t(i)].kind == "header"; }
    bool on_press(float x, float y, int b) override {
        int i = index_at(x, y);
        if (i >= 0 && b == 0x110 && header(i)) { if (toggle_at) toggle_at(i); return true; }
        if (i >= 0 && b == 0x110 && rows && (*rows)[size_t(i)].kind == "group") {
            Rect rr = row_rect(i);
            float cx = rr.x + 6 + float((*rows)[size_t(i)].depth) * 22;
            if (x >= cx && x < cx + 16) { if (toggle_at) toggle_at(i); return true; }
        }
        if (i >= 0 && header(i)) return true;
        return ListView::on_press(x, y, b);
    }
    void select_at(int i, int d) {
        int n = count ? count() : 0;
        if (n == 0) return;
        i = std::clamp(i, 0, n - 1);
        for (int k = 0; k < n; k++) {             // skip the section headers in the direction of travel
            if (!header(i)) { set_current(i); reveal_row(i); update(); return; }
            int j = i + (d ? d : 1);
            if (j < 0 || j >= n) return;
            i = j;
        }
    }
    bool on_key(const KeyEvent &e) override {
        if (!e.pressed) return false;
        int n = count ? count() : 0;
        int page = std::max(1, int(rect.h / row_h) - 1), i = cur_;
        switch (e.sym) {
        case 0xffff: if (del) del(); return true;                                    // Delete
        case 0xff54: select_at(i + 1, 1); return true;                               // Down
        case 0xff52: select_at(i < 0 ? 0 : i - 1, -1); return true;                  // Up
        case 0xff56: select_at(i + page, 1); return true;                            // Page Down
        case 0xff55: select_at(i - page, -1); return true;                           // Page Up
        case 0xff50: select_at(0, 1); return true;                                   // Home
        case 0xff57: select_at(n - 1, -1); return true;                              // End
        case 0xff0d: case 0xff8d:                                                    // Enter
            if (i >= 0 && rows && i < int(rows->size()) && (*rows)[size_t(i)].kind == "group" && toggle_at) toggle_at(i);
            return true;
        case 0xff51: case 0xff53:                                                    // Left / Right
            if (i >= 0 && rows && i < int(rows->size()) && (*rows)[size_t(i)].kind == "group" && (*rows)[size_t(i)].expanded != (e.sym == 0xff53) && toggle_at) toggle_at(i);
            return true;
        case 0xff67: if (menu_key) menu_key(); return true;                          // Menu
        case 0xffc7: if (e.shift) { if (menu_key) menu_key(); return true; } break;  // Shift+F10
        }
        return ListView::on_key(e);
    }
};

class ProcHeader : public Widget {
public:
    std::vector<Col> *cols = nullptr;
    std::function<float(const Col &)> colw;
    std::function<std::string(const std::string &role)> total;
    std::function<void(const std::string &)> sort_req;
    std::string sort_key() const { return g.sort + (g.desc ? " desc" : " asc"); }
    int hot = -1;
    int at(float x) const {
        float cx = rect.x;
        for (size_t i = 0; i < cols->size(); i++) { float w = colw((*cols)[i]); if (x >= cx && x < cx + w) return int(i); cx += w; }
        return -1;
    }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = th();
        float x = rect.x, sc = c.scale();
        for (size_t i = 0; i < cols->size(); i++) {
            const Col &col = (*cols)[i];
            float w = colw(col);
            if (w <= 0) continue;
            if (int(i) == hot && !col.sort.empty()) c.fill({x, rect.y, w, rect.h}, t.hover());
            if (i > 0) c.fill({x, rect.y + 6, 1, rect.h - 12}, t.divider());
            std::string tot = total && !col.role.empty() ? total(col.role) : "";
            float th1 = txt_h(13, Weight::SemiBold, sc), th2 = txt_h(11, Weight::Normal, sc);
            float colh = (tot.empty() ? 0 : th1) + th2, top = rect.y + (rect.h - colh) / 2;
            bool sorted = !col.sort.empty() && g.sort == col.sort;
            float tw = txt_w(col.title, 11, Weight::Normal, sc) + (sorted ? 14 : 0);
            if (!tot.empty()) {
                if (col.right) txt(c, tot, 13, Weight::SemiBold, x + w - 10, top + th1 / 2, t.text1(), 0, 1);
                else txt(c, tot, 13, Weight::SemiBold, x + 10, top + th1 / 2, t.text1());
                top += th1;
            }
            float lx = col.right ? x + w - 10 - tw : x + 10;
            txt(c, col.title, 11, Weight::Normal, lx, top + th2 / 2, t.text2());
            if (sorted) draw_glyph(c, g.desc ? "chevron-down" : "chevron-up", lx + tw - 5, top + th2 / 2, 10, t.text2());
            x += w;
        }
        c.fill({rect.x, rect.y + rect.h - 1, rect.w, 1}, t.divider());
    }
    void on_move(float x, float) override { int h = at(x); if (h != hot) { hot = h; update(); } }
    void on_hover(bool on) override { if (!on) { hot = -1; update(); } }
    bool on_press(float x, float, int b) override { int i = at(x); return b == 0x110 && i >= 0 && !(*cols)[size_t(i)].sort.empty(); }
    void on_click(float x, float, int) override { int i = at(x); if (i >= 0 && !(*cols)[size_t(i)].sort.empty() && sort_req) sort_req((*cols)[size_t(i)].sort); }
    uint32_t cursor_shape() const override { return 0; }
};

class ProcTable : public Widget {
public:
    std::vector<Col> cols;
    std::string selected;
    std::function<void(const std::string &key, float x, float y)> context;
    std::function<void()> sel_changed;
    std::function<std::string(const std::string &)> total;
    ProcHeader *head;
    TList *list;
    // N14: in a narrow window the command line column is hidden first (the name matters more)
    bool hidden(const Col &c) const { return c.role == "cmd" && list->rect.w < 760; }
    float fixed() const { float f = 0; for (auto &c : cols) if (!hidden(c)) f += c.w; return f; }
    // the name column first (N14): in a narrow window (820 px, 150 %) the fixed columns give up to 40 % of their
    // width so the name column keeps 220 px, instead of the name being cut while 상태 stays wide
    float shrink() const {
        float f = fixed(), room = list->rect.w - 8 - 220;
        return f <= 0 || room >= f ? 1.f : std::max(.6f, room / f);
    }
    float colw(const Col &c) const {
        float k = shrink();
        return c.w > 0 ? hidden(c) ? 0.f : std::floor(c.w * k) : std::max(120.f, list->rect.w - fixed() * k - 8);
    }
    explicit ProcTable(std::vector<Col> c) : cols(std::move(c)) {
        head = add<ProcHeader>();
        head->cols = &cols;
        head->colw = [this](const Col &c2) { return colw(c2); };
        head->total = [this](const std::string &r) { return total ? total(r) : std::string(); };
        head->sort_req = [this](const std::string &k) { g.sort_by(k); };
        list = add<TList>();
        list->rows = &g.rows;
        list->row_h = 32;
        list->count = [] { return int(g.rows.size()); };
        list->paint_row = [this](Canvas &c, int i, const Rect &r, const ListView::RowState &s) { paint_row(c, i, r, s); };
        list->toggle_at = [](int i) { if (i >= 0 && i < int(g.rows.size())) g.toggle(g.rows[size_t(i)].key); };
        list->activated = [](int i) { if (i >= 0 && i < int(g.rows.size()) && g.rows[size_t(i)].kind == "group") g.toggle(g.rows[size_t(i)].key); };
        list->selection_changed = [this] {
            int i = list->current();
            std::string k = i >= 0 && i < int(g.rows.size()) && g.rows[size_t(i)].kind != "header" ? g.rows[size_t(i)].key : "";
            if (k != selected) { selected = k; if (sel_changed) sel_changed(); }
        };
        list->context = [this](int i, float x, float y) {
            if (i < 0 || i >= int(g.rows.size()) || g.rows[size_t(i)].kind == "header") return;
            list->set_current(i);
            if (context) context(g.rows[size_t(i)].key, x, y);
        };
        list->del = [this] { if (!selected.empty()) g.end_task(selected); };
        list->menu_key = [this] {
            int i = list->current();
            if (i < 0 || i >= int(g.rows.size()) || !context) return;
            Rect rr = list->row_rect(i);
            context(g.rows[size_t(i)].key, rr.x + 40, rr.y + rr.h);
        };
    }
    void arrange() override {
        head->place({rect.x, rect.y, rect.w, 40});
        list->place({rect.x, rect.y + 40, rect.w, rect.h - 40});
        list->name_w = colw(cols[0]);
    }
    void refresh() {                       // the rows changed: keep the selection on its key and the scroll position
        list->reset();
        int idx = -1;
        if (!selected.empty())
            for (size_t i = 0; i < g.rows.size(); i++) if (g.rows[i].key == selected) { idx = int(i); break; }
        if (idx < 0 && !selected.empty()) { selected.clear(); if (sel_changed) sel_changed(); }   // the process has ended
        list->restore(idx);
        head->update();
        list->update();
    }
    void paint_row(Canvas &c, int i, const Rect &r, const ListView::RowState &s) {
        if (i < 0 || i >= int(g.rows.size())) return;
        const Row &row = g.rows[size_t(i)];
        const auto &t = th();
        if (row.kind == "header") { txt(c, row.name, 13, Weight::SemiBold, r.x + 10, r.y + r.h / 2 + 3, t.text1()); return; }
        bool sel = row.key == selected;
        if (sel || s.hovered) c.round({r.x + 4, r.y, r.w - 8, r.h}, theme::T::rXs, sel ? t.accentSoft() : t.hover());
        float x = r.x + colw(cols[0]);
        for (size_t k = 1; k < cols.size(); k++) {
            const Col &col = cols[k];
            float w = colw(col);
            if (w <= 0) continue;
            if (!col.heat.empty()) { float h = row.heat(col.heat); if (h > 0) c.fill({x, r.y + 1, w, r.h - 2}, with_a(t.accent, .35f * h)); }
            std::string v = row.role(col.role);
            Color fg = col.role == "status" ? t.text2() : t.text1();
            if (col.right) txt(c, v, 12, Weight::Normal, x + w - 10, r.y + r.h / 2, fg, w - 20, 1);
            else txt(c, v, 12, Weight::Normal, x + 10, r.y + r.h / 2, fg, w - 20);
            x += w;
        }
        float nx = r.x + 6 + float(row.depth) * 22, cy = r.y + r.h / 2;
        if (row.kind == "group") draw_glyph(c, row.expanded ? "chevron-down" : "chevron-right", nx + 8, cy, 12, t.text2());
        nx += 22;
        if (!row.icon.empty()) draw_icon(c, row.icon, {nx, cy - 8, 16, 16});
        else draw_glyph(c, "window", nx + 8, cy, 15, t.text2());
        nx += 22;
        txt(c, row.name, 13, Weight::Normal, nx, cy, t.text1(), colw(cols[0]) - 60 - float(row.depth) * 22);
    }
};
ProcTable *g_table = nullptr;

// ---------------------------------------------------------------- pages
class Page : public Widget {
public:
    ~Page() override { if (g_table && owns_table) g_table = nullptr; }
    bool owns_table = false;
    Label *title = nullptr, *subtitle = nullptr;
    Box *tools = nullptr;
    Widget *body = nullptr;
    float body_top = 44;
    void make_title(const std::string &t, const std::string &sub = {}) {
        title = add<Label>(t, 16, Weight::SemiBold);
        if (!sub.empty()) { subtitle = add<Label>(sub, 12); subtitle->tone = Tone::Secondary; }
        tools = add<Box>(Box::Row, 2);
    }
    Button *tool(const std::string &text, const std::string &glyph, std::function<void()> fn) {
        auto *b = tools->add<Button>(text, std::move(fn));
        b->variant = Button::Ghost;
        b->glyph = glyph;
        b->font_size = 12;
        return b;
    }
    void arrange() override {
        float sc = 1;
        if (title) {
            Size ts = title->measure(400);
            if (subtitle) {
                Size ss = subtitle->measure(600);
                title->place({rect.x + 14, rect.y + 12, ts.w, ts.h});
                subtitle->place({rect.x + 14, rect.y + 12 + ts.h, ss.w, ss.h});
            } else title->place({rect.x + 14, std::round(rect.y + 23 - ts.h / 2), ts.w, ts.h});
        }
        if (tools) { Size s = tools->measure(rect.w); tools->place({rect.x + rect.w - 10 - s.w, std::round(rect.y + 23 - s.h / 2), s.w, s.h}); }
        if (body) body->place({rect.x, rect.y + body_top, rect.w, rect.h - body_top});
        (void)sc;
    }
};

std::string total_text(const std::string &role) {
    const tmgr::Totals &t = g.totals;
    if (role == "cpu") { double v = std::round(t.cpu * 10) / 10; return v == std::floor(v) ? fmt("%d%%", int(v)) : fmt("%.1f%%", v); }
    if (role == "mem") return fmt("%d%%", int(std::lround(t.mem)));
    if (role == "disk") return fmt("%d%%", int(std::lround(t.disk)));
    if (role == "net") return fmt("%d%%", int(std::lround(t.net)));
    return {};
}

void run_dialog() {
    auto *field = new TextField(tr("예: konsole"));
    auto dlg = std::make_shared<Dialog *>(nullptr);
    *dlg = Dialog::open(g_win, tr("새 작업 실행"), tr("열 프로그램, 폴더, 문서 또는 인터넷 리소스의 이름을 입력하세요."), {tr("확인"), tr("취소")},
                        [field](int i) {
                            std::string cmd = field->text();
                            if (i == 0 && !tmgr::run_task(cmd)) g_win->toast(rep1(tr("“%1”을(를) 찾을 수 없어요."), cmd));
                        }, 0, 1, field);
    field->submitted = [dlg] { if (*dlg) (*dlg)->finish(0); };
    field->focus();
}

// the row menu of 프로세스 and 세부 정보 (TM-10): end task, efficiency mode, copy the PIDs
void proc_menu(const std::string &sel, float x, float y, std::function<void()> changed) {
    bool eff = g.is_efficient(sel);
    MenuItem e1; e1.text = tr("작업 끝내기"); e1.glyph = "ban"; e1.shortcut = "Delete"; e1.fn = [sel] { g.end_task(sel); };
    MenuItem e2; e2.text = eff ? tr("효율성 모드 끄기") : tr("효율성 모드"); e2.glyph = "leaf";
    e2.fn = [sel, changed] { g.toggle_efficiency(sel); if (changed) changed(); };
    MenuItem e3; e3.text = tr("PID 복사"); e3.glyph = "copy";
    e3.fn = [sel] {
        std::vector<std::string> v;
        for (int p : g.pids_of(sel)) v.push_back(std::to_string(p));
        Wl::get().set_clipboard(sk::join(v, " "));
    };
    Menu::popup(g_win, x, y, {e1, e2, MenuItem::sep(), e3});
}

class ProcessesPage : public Page {
public:
    ProcTable *table;
    Button *end_b, *eff_b, *view_b;
    bool efficient = false;
    ProcessesPage() {
        make_title(tr("프로세스"));
        tool(tr("새 작업 실행"), "run", [] { run_dialog(); });
        end_b = tool(tr("작업 끝내기"), "ban", [this] { g.end_task(table->selected); });
        eff_b = tool(tr("효율성 모드"), "leaf", [this] { efficient = g.toggle_efficiency(table->selected); eff_b->checked = efficient; eff_b->update(); });
        eff_b->checkable = true;
        view_b = tool(tr("보기"), "eye", [this] { view_menu(); });
        view_b->chevron = true;
        table = new ProcTable({{tr("이름"), "", 0, false, "", "name"}, {tr("상태"), "status", 130},
                               {"CPU", "cpu", 80, true, "hcpu", "cpu"}, {tr("메모리"), "mem", 96, true, "hmem", "mem"},
                               {tr("디스크"), "disk", 90, true, "hdisk", "disk"}, {tr("네트워크"), "net", 84, true, "", "net"}});
        adopt(table);
        body = table;
        table->total = total_text;
        table->sel_changed = [this] { sync(); };
        table->context = [this](const std::string &, float x, float y) { context_menu(x, y); };
        g_table = table;
        owns_table = true;
        sync();
    }
    bool can_act() const { return !table->selected.empty() && !sk::starts(table->selected, "h:"); }
    void sync() {
        efficient = can_act() && g.is_efficient(table->selected);
        end_b->set_enabled(can_act());
        eff_b->set_enabled(can_act());
        eff_b->checked = efficient;
        eff_b->update();
    }
    void context_menu(float x, float y) { proc_menu(table->selected, x, y, [this] { sync(); }); }
    void view_menu() {
        MenuItem r; r.text = tr("지금 새로 고침"); r.glyph = "refresh"; r.shortcut = "F5"; r.fn = [] { g.tick(); };
        std::vector<MenuItem> items{r, MenuItem::sep()};
        auto speed = [&](const std::string &t, int v, bool on) {
            MenuItem m; m.text = t; m.checkable = true; m.checked = on; m.fn = [v] { g.set_interval(v); };
            items.push_back(m);
        };
        speed(tr("업데이트 속도: 높음"), 500, g.interval == 500);
        speed(tr("업데이트 속도: 보통"), 1000, g.interval == 1000 || g.interval == 2000);   // 2 s: the potato tier's normal
        speed(tr("업데이트 속도: 낮음"), 4000, g.interval == 4000);
        speed(tr("일시 중지"), 0, g.interval == 0);
        Menu::popup(g_win, view_b->rect.x, view_b->rect.y + view_b->rect.h + 2, items);
    }
};

class SimpleTablePage : public Page {
public:
    ProcTable *table;
    Button *end_b = nullptr;
    SimpleTablePage(const std::string &t, const std::string &sub, std::vector<Col> cols, bool end_task) {
        make_title(t, sub);
        if (end_task) end_b = tool(tr("작업 끝내기"), "ban", [this] { g.end_task(table->selected); });
        table = new ProcTable(std::move(cols));
        adopt(table);
        body = table;
        body_top = sub.empty() ? 44 : 56;
        if (end_b) { end_b->set_enabled(false); table->sel_changed = [this] { end_b->set_enabled(!table->selected.empty()); }; }
        if (end_task) table->context = [](const std::string &key, float x, float y) { proc_menu(key, x, y, nullptr); };
        g_table = table;
        owns_table = true;
    }
};

// ---- 성능
class SideList : public ListView {
public:
    SideList() { row_h = 66; gap = 4; }
};
class SensorRows : public Widget {
public:
    const std::vector<tmgr::PerfItem::SRow> *rows = nullptr;
    Size measure(float) override {
        float h = 0;
        if (rows) for (auto &r : *rows) h += r.h.empty() ? 22 : 30;
        return {0, h};
    }
    void paint(Canvas &c, const Rect &) override {
        if (!rows) return;
        const auto &t = th();
        float colw = std::max(90.f, std::min(140.f, (rect.w + 8 - 220) / 3)), w = rect.w, y = rect.y;
        auto lvc = [&](const std::string &lv) { return lv == "hot" ? t.danger() : lv == "warm" ? Color::rgb(0xD89B1E) : t.text1(); };
        for (auto &r : *rows) {
            if (!r.h.empty()) { txt(c, r.h, 12, Weight::SemiBold, rect.x, y + 30 - 4 - 8, t.text1()); y += 30; continue; }
            float cy = y + 11;
            txt(c, r.l, 12, Weight::Normal, rect.x + 12, cy, t.text2(), w - 3 * colw - 12);
            float x = rect.x + w - 3 * colw;
            txt(c, r.c, 12, Weight::SemiBold, x + colw, cy, lvc(r.lv), colw, 1);
            txt(c, r.mn, 12, Weight::Normal, x + 2 * colw, cy, t.text2(), colw, 1);
            txt(c, r.mx, 12, Weight::Normal, x + 3 * colw, cy, t.text2(), colw, 1);
            y += 22;
        }
    }
};

class PerfDetail : public Widget {
public:
    Scroll *sens;
    SensorRows *srows;
    float frame_y = 0, frame_h = 0;
    PerfDetail() {
        sens = add<Scroll>();
        srows = new SensorRows();
        sens->set_content(srows);
    }
    const tmgr::PerfItem *item() const {
        for (auto &it : g.items) if (it.key == g.perf_cur) return &it;
        return g.items.empty() ? nullptr : &g.items[0];
    }
    // the stats under the graph: the kv grid (2 columns beside the info list, else 3) and the info list. In a narrow
    // window the kv grid drops to fewer columns and the info list moves under it, so nothing overlaps (TM-6).
    struct KvL { int cols = 3; std::vector<float> cw; bool stacked = false; float kv_h = 0, info_h = 0, ix = 0; };
    KvL kv_layout(const tmgr::PerfItem &it, float sc, float w) const {
        KvL L;
        bool has_info = !it.info.empty();
        auto widths = [&](int cols) {
            std::vector<float> cw(size_t(cols), 0);
            for (size_t i = 0; i < it.kv.size(); i++) {
                bool note = it.kv[i].size() > 2 && it.kv[i][2] == "note";
                float cwid = std::max(txt_w(it.kv[i][0], 11, Weight::Normal, sc), txt_w(it.kv[i][1], note ? 12 : 17, note ? Weight::Normal : Weight::SemiBold, sc));
                cw[i % size_t(cols)] = std::max(cw[i % size_t(cols)], std::max(cwid, has_info ? 110.f : 0.f));
            }
            return cw;
        };
        auto total = [](const std::vector<float> &cw) { float s = 0; for (float v : cw) s += v; return s + 28 * float(cw.size() - 1); };
        const float info_min = 120 + 16 + 150;
        L.cols = has_info ? 2 : 3;
        L.cw = widths(L.cols);
        float room = has_info ? w * .5f : w;
        if (has_info && total(L.cw) > room - 12) {
            if (total(L.cw) + 24 + info_min <= w) room = w - info_min - 24;     // the info list narrower, still beside
            else { L.stacked = true; room = w; }
        }
        while (L.cols > 1 && total(L.cw) > room) L.cw = widths(--L.cols);
        float ih = txt_h(12, Weight::Normal, sc);
        for (size_t i = 0; i < it.kv.size(); i += size_t(L.cols)) {
            float rh = 0;
            for (size_t k = i; k < std::min(it.kv.size(), i + size_t(L.cols)); k++) {
                bool note = it.kv[k].size() > 2 && it.kv[k][2] == "note";
                rh = std::max(rh, txt_h(11, Weight::Normal, sc) + (note ? txt_h(12, Weight::Normal, sc) : txt_h(17, Weight::SemiBold, sc)));
            }
            L.kv_h += rh + (i ? 10 : 0);
        }
        L.info_h = has_info ? float(it.info.size()) * ih + float(it.info.size() - 1) * 5 : 0;
        L.ix = L.stacked || !has_info ? 0 : std::max(w * .5f + 12, total(L.cw) + 24);   // the info list's x
        return L;
    }
    float stats_h(const tmgr::PerfItem &it, float sc, float w) const {
        KvL L = kv_layout(it, sc, w);
        return L.stacked ? L.kv_h + 16 + L.info_h : std::max(L.kv_h, L.info_h);
    }
    void arrange() override {
        const tmgr::PerfItem *it = item();
        float sc = scale();
        bool sensors = it && it->key == "sensors";
        float y = txt_h(24, Weight::SemiBold, sc) + 10 + txt_h(11, Weight::Normal, sc) + 4;
        frame_y = y;
        frame_h = sensors ? 110 : std::max(90.f, rect.h - y - (it ? stats_h(*it, sc, rect.w) : 0) - 24);   // a short window: the graph gives way to the stats
        srows->rows = sensors ? &it->rows : nullptr;
        bool show = sensors && !it->rows.empty();
        sens->set_visible(show);
        float st = rect.y + frame_y + frame_h + 14 + 22;
        if (show) { sens->place({rect.x, st, rect.w, rect.y + rect.h - st}); srows->relayout(); }
    }
    void paint(Canvas &c, const Rect &dirty) override {
        const tmgr::PerfItem *it = item();
        if (!it) return;
        const auto &t = th();
        float sc = c.scale(), x = rect.x, w = rect.w;
        bool sensors = it->key == "sensors";
        float t1 = txt_h(24, Weight::SemiBold, sc);
        float tw = txt(c, it->title, 24, Weight::SemiBold, x, rect.y + t1 / 2, t.text1());
        txt(c, it->model, 13, Weight::Normal, x + w, rect.y + t1 / 2 + 3, t.text1(), w - tw - 20, 1);
        float ly = rect.y + t1 + 10, lh = txt_h(11, Weight::Normal, sc), lcy = ly + lh / 2;
        std::string cap = it->key == "cpu" ? tr("60초 동안의 사용률(%)") : it->key == "mem" ? tr("메모리 사용량") : sensors ? tr("60초 동안의 온도")
                        : sk::starts(it->key, "bat:") ? tr("60초 동안의 충전량(%)") : tr("60초");
        txt(c, cap, 11, Weight::Normal, x, lcy, t.text2());
        std::string pct = sensors ? "100 °C" : it->max > 0 ? "100%" : "";
        float pw = txt(c, pct, 11, Weight::Normal, x + w, lcy, t.text2(), 0, 1);
        if (!it->temp.empty() && !it->thist.empty()) {
            Color lc = it->tlevel == "hot" ? t.danger() : it->tlevel == "warm" ? Color::rgb(0xD89B1E) : t.text2();
            std::string s = tr("온도") + " " + it->temp;
            float sw = txt_w(s, 11, Weight::Normal, sc), rx = x + w - pw - 16;
            txt(c, s, 11, Weight::Normal, rx, lcy, lc, 0, 1);
            c.round({rx - sw - 6 - 14, lcy - 1, 14, 2}, 1, TEMP_LINE);
        }
        Rect fr{x, rect.y + frame_y, w, frame_h};
        c.fill(fr, t.windowBg());
        c.border(fr, 0, 1, with_a(t.accent, .55f));
        draw_graph(c, {fr.x + 1, fr.y + 1, fr.w - 2, fr.h - 2}, it->hist, it->max, sensors ? TEMP_LINE : t.accent, true, it->thist,
                   100, TEMP_LINE);
        float gy = fr.y + fr.h + 16;
        if (sensors) {
            float sy = fr.y + fr.h + 14;
            if (it->rows.empty()) {
                txt(c, it->empty, 13, Weight::Normal, x + w / 2, sy + (rect.y + rect.h - sy) / 2, t.text2(), 0, 2);
            } else {
                float colw = std::max(90.f, std::min(140.f, (w - 220) / 3));
                float cy = sy + 11;
                txt(c, tr("센서"), 11, Weight::Normal, x, cy, t.text2());
                for (int k = 0; k < 3; k++)
                    txt(c, k == 0 ? tr("현재") : k == 1 ? tr("최소") : tr("최대"), 11, Weight::Normal, x + w - 8 - float(2 - k) * colw, cy, t.text2(), 0, 1);
            }
            paint_children(c, dirty);
            return;
        }
        bool has_info = !it->info.empty();
        KvL L = kv_layout(*it, sc, w);
        int cols = L.cols;
        const std::vector<float> &cw = L.cw;
        float ry = gy;
        for (size_t i = 0; i < it->kv.size(); i += size_t(cols)) {
            float cx = x, rh = 0;
            for (size_t k = i; k < std::min(it->kv.size(), i + size_t(cols)); k++) {
                const auto &kv = it->kv[k];
                bool note = kv.size() > 2 && kv[2] == "note";
                float h1 = txt_h(11, Weight::Normal, sc), h2 = note ? txt_h(12, Weight::Normal, sc) : txt_h(17, Weight::SemiBold, sc);
                txt(c, kv[0], 11, Weight::Normal, cx, ry + h1 / 2, t.text2());
                txt(c, kv[1], note ? 12 : 17, note ? Weight::Normal : Weight::SemiBold, cx, ry + h1 + h2 / 2, note ? t.text2() : t.text1());
                rh = std::max(rh, h1 + h2);
                cx += cw[k - i] + 28;
            }
            ry += rh + 10;
        }
        if (has_info) {
            float ix = x + L.ix, iw = x + w - ix, ih = txt_h(12, Weight::Normal, sc), iy = L.stacked ? gy + L.kv_h + 16 : gy;
            for (auto &[k, v] : it->info) {
                txt(c, k, 12, Weight::Normal, ix, iy + ih / 2, t.text2(), 120);
                txt(c, v, 12, Weight::Normal, ix + 120 + 16, iy + ih / 2, t.text1(), iw - 120 - 16);
                iy += ih + 5;
            }
        }
    }
};

class PerformancePage : public Page {
public:
    SideList *side;
    PerfDetail *detail;
    PerformancePage() {
        make_title(tr("성능"));
        side = add<SideList>();
        side->count = [] { return int(g.items.size()); };
        side->paint_row = [this](Canvas &c, int i, const Rect &r, const ListView::RowState &s) { paint_side(c, i, r, s); };
        side->selection_changed = [this] {
            int i = side->current();
            if (i >= 0 && i < int(g.items.size())) { g.perf_cur = g.items[size_t(i)].key; detail->relayout(); detail->update(); side->update(); }
        };
        detail = add<PerfDetail>();
    }
    void arrange() override {
        Page::arrange();
        side->place({rect.x + 8, rect.y + 48, 230, rect.h - 48 - 8});
        detail->place({rect.x + 8 + 230 + 18, rect.y + 48, rect.w - (8 + 230 + 18) - 18, rect.h - 48 - 12});
    }
    void refresh() {
        side->reset();
        int idx = -1;
        for (size_t i = 0; i < g.items.size(); i++) if (g.items[i].key == g.perf_cur) idx = int(i);
        if (idx < 0 && !g.items.empty()) { idx = 0; g.perf_cur = g.items[0].key; }
        side->update();
        detail->relayout();
        detail->update();
    }
    void paint_side(Canvas &c, int i, const Rect &r0, const ListView::RowState &s) {
        if (i < 0 || i >= int(g.items.size())) return;
        const auto &it = g.items[size_t(i)];
        const auto &t = th();
        Rect r{r0.x, r0.y, r0.w - 6, r0.h};
        bool sel = it.key == g.perf_cur;
        if (sel || s.hovered) c.round(r, theme::T::rSm, sel ? t.accentSoft() : t.hover());
        if (sel) c.round({r.x, r.y + r.h / 2 - 9, 3, 18}, 1.5f, t.accent);
        Rect sp{r.x + 10, r.y + (r.h - 46) / 2, 70, 46};
        c.round(sp, theme::T::rXs, t.windowBg());
        c.border(sp, theme::T::rXs, 1, with_a(t.accent, .5f));
        draw_graph(c, {sp.x + 1, sp.y + 1, sp.w - 2, sp.h - 2}, it.hist, it.max, t.accent, false);
        float sc = c.scale(), tx = r.x + 92, tw = r.w - 98;
        auto subs = sk::split(it.sub, '\n');
        if (subs.size() > 2) subs.resize(2);
        if (!subs.empty() && txt_w(subs[0], 11, Weight::Normal, sc) > tw) {   // a long first line (a GPU name): wrap at a word (TM-24)
            std::string s = subs[0];
            size_t cut = std::string::npos;
            for (size_t p = s.find(' '); p != std::string::npos; p = s.find(' ', p + 1))
                if (txt_w(s.substr(0, p), 11, Weight::Normal, sc) <= tw) cut = p; else break;
            if (cut != std::string::npos) { subs[0] = s.substr(cut + 1); subs.insert(subs.begin(), s.substr(0, cut)); }   // up to 3 lines: 66 px rows hold them
        }
        float h1 = txt_h(13, Weight::SemiBold, sc), h2 = txt_h(11, Weight::Normal, sc), hh = h1 + h2 * float(subs.size());
        float y = r.y + (r.h - hh) / 2;
        txt(c, it.title, 13, Weight::SemiBold, tx, y + h1 / 2, t.text1(), tw);
        y += h1;
        for (auto &l : subs) { txt(c, l, 11, Weight::Normal, tx, y + h2 / 2, t.text2(), tw); y += h2; }
    }
};
PerformancePage *g_perf_page = nullptr;

// ---- 시작 앱
class StartupPage : public Page {
public:
    std::vector<tmgr::StartRow> rows;
    std::string sel;
    bool desc = false;
    ListView *list;
    Button *on_b, *off_b;
    int later = -1;
    struct Head : public Widget {
        StartupPage *p;
        void paint(Canvas &c, const Rect &) override {
            const auto &t = th();
            float x = rect.x;
            const char *names[] = {"이름", "게시자", "상태", "시작 영향"};
            for (int i = 0; i < 4; i++) {
                float w = p->cw(i);
                if (i > 0) c.fill({x, rect.y + 7, 1, 22}, t.divider());
                float tw = txt(c, tr(names[i]), 11, Weight::Normal, x + 10, rect.y + 18, t.text2());
                if (i == 0) draw_glyph(c, p->desc ? "chevron-down" : "chevron-up", x + 10 + tw + 4 + 5, rect.y + 18, 10, t.text2());
                x += w;
            }
            c.fill({rect.x, rect.y + rect.h, rect.w, 1}, t.divider());
        }
        bool on_press(float x, float, int b) override { return b == 0x110 && x < rect.x + p->cw(0); }
        void on_click(float x, float, int) override { if (x < rect.x + p->cw(0)) { p->desc = !p->desc; p->reload(); } }
    } *head;
    float cw(int i) const { static const float w[] = {0, 170, 100, 110}; return i == 0 ? std::max(160.f, rect.w - 380) : w[i]; }
    StartupPage() {
        make_title(tr("시작 앱"));
        auto parts = sk::split(tr("사용|사용 안 함"), '|');
        on_b = tool(parts.empty() ? "" : parts[0], "check-circle", [this] { tmgr::set_startup_enabled(sel, true, done_cb()); reload(); });
        off_b = tool(parts.size() > 1 ? parts[1] : "", "ban", [this] { tmgr::set_startup_enabled(sel, false, done_cb()); reload(); });
        head = add<Head>();
        head->p = this;
        list = add<ListView>();
        list->row_h = 32;
        list->count = [this] { return int(rows.size()); };
        list->paint_row = [this](Canvas &c, int i, const Rect &r, const ListView::RowState &s) { paint_row(c, i, r, s); };
        list->selection_changed = [this] { int i = list->current(); sel = i >= 0 && i < int(rows.size()) ? rows[size_t(i)].id : ""; sync(); list->update(); };
        list->context = [this](int i, float x, float y) {
            if (i < 0 || i >= int(rows.size())) return;
            list->set_current(i);
            bool en = rows[size_t(i)].enabled;
            auto ps = sk::split(tr("사용|사용 안 함"), '|');
            MenuItem m;
            m.text = ps.size() > 1 ? ps[en ? 1 : 0] : "";
            std::string id = rows[size_t(i)].id;
            m.fn = [this, id, en] { tmgr::set_startup_enabled(id, !en, done_cb()); reload(); };
            Menu::popup(g_win, x, y, {m});
        };
        reload();
        later = Loop::get().after(2500, [this] { later = -1; reload(); });   // publishers are looked up in the background
    }
    ~StartupPage() override { if (later >= 0) Loop::get().cancel(later); }
    static std::function<void(bool)> done_cb() { return [](bool ok) { if (!ok && g_win) g_win->toast(tr("시작 앱 설정을 바꾸지 못했어요.")); }; }
    const tmgr::StartRow *sel_row() const { for (auto &r : rows) if (r.id == sel) return &r; return nullptr; }
    void sync() {
        auto *r = sel_row();
        on_b->set_enabled(r && !r->enabled);
        off_b->set_enabled(r && r->enabled);
    }
    void reload() {
        rows = tmgr::startup_apps(g.procs);
        // localeCompare: case-insensitive order
        std::stable_sort(rows.begin(), rows.end(), [this](const tmgr::StartRow &a, const tmgr::StartRow &b) {
            std::string x = sk::lower(a.name), y = sk::lower(b.name);
            return desc ? y < x : x < y;
        });
        list->reset();
        int idx = -1;
        for (size_t i = 0; i < rows.size(); i++) if (rows[i].id == sel) idx = int(i);
        if (idx >= 0) list->set_current(idx, true);
        sync();
        list->update();
        head->update();
        update();
    }
    void arrange() override {
        Page::arrange();
        head->place({rect.x, rect.y + 44, rect.w, 36});
        list->place({rect.x, rect.y + 44 + 36 + 2, rect.w, rect.h - 82});
    }
    void paint(Canvas &c, const Rect &dirty) override {
        Page::paint(c, dirty);
        if (rows.empty()) txt(c, tr("시작할 때 실행되는 앱이 없어요"), 13, Weight::Normal, rect.x + rect.w / 2, rect.y + rect.h / 2, th().text2(), 0, 2);
    }
    void paint_row(Canvas &c, int i, const Rect &r, const ListView::RowState &s) {
        if (i < 0 || i >= int(rows.size())) return;
        const auto &row = rows[size_t(i)];
        const auto &t = th();
        bool sl = row.id == sel;
        if (sl || s.hovered) c.round({r.x + 4, r.y, r.w - 8, r.h}, theme::T::rXs, sl ? t.accentSoft() : t.hover());
        float cy = r.y + r.h / 2, x = r.x;
        if (!row.icon.empty()) draw_icon(c, row.icon, {x + 12, cy - 8, 16, 16});
        else draw_glyph(c, "window", x + 20, cy, 15, t.text1());
        txt(c, row.name, 13, Weight::Normal, x + 36, cy, t.text1(), cw(0) - 44);
        x += cw(0);
        txt(c, row.publisher, 12, Weight::Normal, x + 10, cy, t.text2(), cw(1) - 10);
        x += cw(1);
        auto st = sk::split(tr("사용,사용 안 함"), ',');
        txt(c, st.size() > 1 ? st[row.enabled ? 0 : 1] : "", 12, Weight::Normal, x + 10, cy, t.text1(), cw(2) - 10);
        x += cw(2);
        txt(c, row.impact.empty() ? tr("측정되지 않음") : row.impact, 12, Weight::Normal, x + 10, cy, row.impact.empty() ? t.text3() : t.text1(), cw(3) - 10);
    }
};

// ---- 서비스
std::vector<tmgr::SvcRow> g_services;
class ServicesPage : public Page {
public:
    std::vector<tmgr::SvcRow> rows;
    std::string sel;
    ListView *list;
    std::vector<Button *> acts;
    int later = -1;
    bool alive = true;
    std::shared_ptr<bool> token = std::make_shared<bool>(true);
    struct Head : public Widget {
        ServicesPage *p;
        void paint(Canvas &c, const Rect &) override {
            const auto &t = th();
            float x = rect.x;
            const char *names[] = {"이름", "설명", "상태"};
            for (int i = 0; i < 3; i++) {
                if (i > 0) c.fill({x, rect.y + 7, 1, 22}, t.divider());
                txt(c, tr(names[i]), 11, Weight::Normal, x + 10, rect.y + 18, t.text2());
                x += p->cw(i);
            }
            c.fill({rect.x, rect.y + rect.h, rect.w, 1}, t.divider());
        }
    } *head;
    float cw(int i) const { return i == 0 ? 240 : i == 1 ? std::max(200.f, rect.w - 360) : 120; }
    ServicesPage() {
        make_title(tr("서비스"));
        acts.push_back(tool(tr("시작"), "play", [this] { act("start"); }));
        acts.push_back(tool(tr("중지"), "ban", [this] { act("stop"); }));
        acts.push_back(tool(tr("다시 시작"), "refresh", [this] { act("restart"); }));
        tools->add<IconButton>("refresh", [this] { reload(); }, tr("새로 고침"));
        head = add<Head>();
        head->p = this;
        list = add<ListView>();
        list->row_h = 30;
        list->count = [this] { return int(rows.size()); };
        list->paint_row = [this](Canvas &c, int i, const Rect &r, const ListView::RowState &s) {
            if (i < 0 || i >= int(rows.size())) return;
            const auto &row = rows[size_t(i)];
            const auto &t = th();
            bool sl = row.unit == sel;
            if (sl || s.hovered) c.round({r.x + 4, r.y, r.w - 8, r.h}, theme::T::rXs, sl ? t.accentSoft() : t.hover());
            float cy = r.y + r.h / 2;
            txt(c, row.name, 12, Weight::Normal, r.x + 12, cy, t.text1(), cw(0) - 12);
            txt(c, row.desc, 12, Weight::Normal, r.x + cw(0) + 10, cy, t.text2(), cw(1) - 10);
            txt(c, row.state, 12, Weight::Normal, r.x + cw(0) + cw(1) + 10, cy, row.running ? t.text1() : t.text3(), cw(2) - 10);
        };
        list->selection_changed = [this] { int i = list->current(); sel = i >= 0 && i < int(rows.size()) ? rows[size_t(i)].unit : ""; sync(); list->update(); };
        list->context = [this](int i, float x, float y) {   // TM-10: the toolbar actions on the row
            if (i < 0 || i >= int(rows.size())) return;
            list->set_current(i);
            sel = rows[size_t(i)].unit;
            sync();
            MenuItem a; a.text = tr("시작"); a.glyph = "play"; a.fn = [this] { act("start"); };
            MenuItem b; b.text = tr("중지"); b.glyph = "ban"; b.fn = [this] { act("stop"); };
            MenuItem c; c.text = tr("다시 시작"); c.glyph = "refresh"; c.fn = [this] { act("restart"); };
            Menu::popup(g_win, x, y, {a, b, c});
        };
        rows = g_services;
        sync();
        reload();
    }
    ~ServicesPage() override { *token = false; if (later >= 0) Loop::get().cancel(later); }
    void sync() { for (auto *b : acts) b->set_enabled(!sel.empty()); }
    void act(const std::string &a) {
        tmgr::service_action(sel, a);
        if (later >= 0) Loop::get().cancel(later);
        later = Loop::get().after(2500, [this] { later = -1; reload(); });
    }
    void reload() {
        auto out = std::make_shared<std::vector<tmgr::SvcRow>>();
        auto ok = std::make_shared<bool>(false);
        auto tok = token;
        sk::work::run([out, ok] { *ok = tmgr::list_services(*out); }, [this, out, ok, tok] {
            if (*ok) g_services = *out;
            if (!*tok) return;
            rows = g_services;
            list->reset();
            int idx = -1;
            for (size_t i = 0; i < rows.size(); i++) if (rows[i].unit == sel) idx = int(i);
            if (idx >= 0) list->set_current(idx, true);
            list->update();
        });
    }
    void arrange() override {
        Page::arrange();
        head->place({rect.x, rect.y + 44, rect.w, 36});
        list->place({rect.x, rect.y + 44 + 36 + 2, rect.w, rect.h - 82});
    }
};

// ---- 설정
class SettingsPage : public Widget {
public:
    Scroll *sc;
    SettingsPage() {
        sc = add<Scroll>();
        auto *col = new Box(Box::Column, 4);
        col->pad[0] = 14; col->pad[1] = 20; col->pad[2] = 32; col->pad[3] = 20;
        sc->set_content(col);
        auto *t = col->add<Label>(tr("설정"), 16, Weight::SemiBold);
        t->halign = Align::Start;
        col->add<Spacer>(8, 0);
        static const std::vector<std::string> keys{"processes", "performance", "apphistory", "startup", "users", "details", "services"};
        int cur = int(std::find(keys.begin(), keys.end(), g.start_page) - keys.begin());
        auto *r1 = col->add<SettingsRow>(tr("기본 시작 페이지"), tr("작업 관리자를 열 때 처음 보이는 페이지"), "home");
        r1->set_control(new Dropdown({tr("프로세스"), tr("성능"), tr("앱 기록"), tr("시작 앱"), tr("사용자"), tr("세부 정보"), tr("서비스")},
                                     cur < int(keys.size()) ? cur : 0, [](int i) { g.start_page = keys[size_t(i)]; g.save_conf(); }));
        static const std::vector<int> vals{500, 1000, 4000, 0};
        int iv = g.interval == 2000 ? 1000 : g.interval;     // 2 s: the weak PC's 보통
        int ci = int(std::find(vals.begin(), vals.end(), iv) - vals.begin());
        auto *r2 = col->add<SettingsRow>(tr("실시간 업데이트 속도"), tr("창이 보일 때만 새로 고쳐요"), "refresh");
        r2->set_control(new Dropdown({tr("높음"), tr("보통"), tr("낮음"), tr("일시 중지")}, ci < 4 ? ci : 0, [](int i) { g.set_interval(vals[size_t(i)]); }));
    }
    void arrange() override { sc->place(rect); }
};

// ---------------------------------------------------------------- window chrome
class Pane : public Widget {
public:
    Widget *cur = nullptr;
    PerformancePage *perf = nullptr;
    void show(const std::string &p) {
        if (cur) { Widget *old = cur; cur = nullptr; remove(old); }   // the old page first (and its table), then the new one
        g.set_page(p);
        if (p == "performance") {
            if (!perf) { perf = new PerformancePage(); adopt(perf); g_perf_page = perf; }
            perf->set_visible(true);
            perf->refresh();
        } else {
            if (perf) perf->set_visible(false);
            Widget *w = nullptr;
            if (p == "processes") w = new ProcessesPage();
            else if (p == "details")
                w = new SimpleTablePage(tr("세부 정보"), "", {{tr("이름"), "", 0, false, "", "name"}, {"PID", "pid", 80, true}, {tr("상태"), "status", 110},
                                                           {tr("사용자 이름"), "user", 120}, {"CPU", "cpu", 80, true, "", "cpu"}, {tr("메모리"), "mem", 100, true, "", "mem"},
                                                           {tr("스레드"), "threads", 70, true}, {tr("명령줄"), "cmd", 260}}, true);
            else if (p == "users")
                w = new SimpleTablePage(tr("사용자"), "", {{tr("사용자"), "", 0}, {tr("상태"), "status", 160}, {"CPU", "cpu", 90, true, "hcpu"},
                                                        {tr("메모리"), "mem", 110, true, "hmem"}, {tr("디스크"), "disk", 100, true, "hdisk"}}, false);
            else if (p == "apphistory")
                w = new SimpleTablePage(tr("앱 기록"), tr("지금 열려 있는 앱이 지금까지 사용한 리소스"),
                                        {{tr("이름"), "", 0}, {tr("CPU 시간"), "status", 140, true}, {tr("메모리"), "mem", 120, true}, {tr("디스크"), "disk", 120, true}}, false);
            else if (p == "startup") w = new StartupPage();
            else if (p == "services") w = new ServicesPage();
            else if (p == "settings") w = new SettingsPage();
            if (w) { adopt(w); cur = w; }
            if (g_table) { g_table->refresh(); g_table->list->focus(); }
        }
        relayout();
        update();
    }
    void arrange() override {
        Rect r{rect.x, rect.y, rect.w, rect.h};
        for (auto *k : kids_) k->place(r);
    }
    void paint(Canvas &c, const Rect &dirty) override {
        // card colour, only the top-left corner rounded
        const auto &t = th();
        float rr = theme::T::rSm;
        c.round({rect.x, rect.y, rect.w + rr, rect.h + rr}, rr, t.card());
        paint_children(c, dirty);
    }
    bool clips() const override { return true; }
};

class Rail : public Widget {
public:
    bool open = true;
    IconButton *menu;
    std::vector<std::pair<std::string, NavItem *>> items;
    NavItem *settings;
    std::function<void(const std::string &)> go;
    Rail() {
        menu = add<IconButton>("menu", [this] { open = !open; menu->tip = open ? tr("탐색 축소") : tr("탐색 확장"); for (auto &[k, n] : items) n->collapsed = !open; settings->collapsed = !open; relayout(); });
        menu->box = 36;
        menu->icon_size = 17;
        menu->tip = tr("탐색 축소");
        const std::vector<std::array<std::string, 3>> pages{{"processes", "프로세스", "grid"}, {"performance", "성능", "activity"}, {"apphistory", "앱 기록", "history"},
                                                            {"startup", "시작 앱", "gauge"}, {"users", "사용자", "users"}, {"details", "세부 정보", "list"}, {"services", "서비스", "package"}};
        for (auto &p : pages) {
            std::string key = p[0];
            auto *n = add<NavItem>(tr(p[1]), p[2], [this, key] { if (go) go(key); });
            items.push_back({key, n});
        }
        settings = add<NavItem>(tr("설정"), "settings", [this] { if (go) go("settings"); });
    }
    void select(const std::string &p) {
        for (auto &[k, n] : items) n->set_selected(k == p);
        settings->set_selected(p == "settings");
    }
    Size measure(float) override { return {open ? 200.f : 48.f, 0}; }
    void arrange() override {
        float x = rect.x + 4, w = rect.w - 8, y = rect.y;
        menu->place({x + 2, y, 36, 36});
        y += 36 + 2 + 4 + 2;
        for (auto &[k, n] : items) { n->place({x, y, w, 36}); y += 36 + 2; }
        settings->place({x, rect.y + rect.h - 10 - 36, w, 36});
    }
};

class Root : public Widget {
public:
    TextField *search;
    Rail *rail;
    Pane *pane;
    Root() {
        search = add<TextField>(tr("이름 또는 PID를 입력하여 검색"), [](const std::string &s) { g.set_filter(s); });
        search->glyph = "search";
        search->clearable = true;
        rail = add<Rail>();
        pane = add<Pane>();
        rail->go = [this](const std::string &p) { go(p); };
    }
    void go(const std::string &p) { rail->select(p); pane->show(p); }
    void arrange() override {
        search->place({rect.x + std::round((rect.w - 360) / 2), rect.y + 6, 360, 30});
        float rw = rail->open ? 200 : 48;
        rail->place({rect.x, rect.y + 42, rw, rect.h - 42});
        pane->place({rect.x + rw, rect.y + 42, rect.w - rw, rect.h - 42});
    }
    void paint(Canvas &c, const Rect &dirty) override {
        c.fill(rect, th().windowBg());
        paint_children(c, dirty);
        g.painted = true;
        if (g.hidden) Loop::get().after(0, [] { g.exposed_again(); });
    }
};
Root *g_root = nullptr;
} // namespace

int main(int argc, char **argv) {
    // the shell (Type=notify) leaves its NOTIFY_SOCKET in the environment of what it starts: nothing here may
    // notify, or systemd logs "Got notification message … reception is disabled" for our unit (TM-36)
    unsetenv("NOTIFY_SOCKET");
    std::vector<std::string> args(argv + 1, argv + argc);
    if (sk::instance::forward(APP_ID, args)) return 0;
    g.load_conf();
    g.page = g.start_page;
    if (!app::init(argc, argv, nullptr)) return 1;
    g.tick();                    // the first sweep starts while the window is being set up
    int aw = 1280, ah = 800;
    for (auto *o : Wl::get().outputs)
        if (o->lw > 0) { aw = o->lw; ah = o->lh; break; }
    auto *win = new Window(tr("작업 관리자"), APP_ID, std::min(1180, aw - 60), std::min(768, ah - 60 - 48));
    g_win = win;
    win->set_min_size(std::min(820, aw - 40), std::min(460, ah - 60 - 48));   // inside a small screen too (150 % on 1280x800)
    win->remember_size(APP_ID);
    g_root = new Root();
    win->set_root(g_root);
    g.rows_changed = [] { if (g_table) g_table->refresh(); };
    g.totals_changed = [] { if (g_table) g_table->head->update(); };
    g.perf_changed = [] { if (g_perf_page && g_perf_page->visible) g_perf_page->refresh(); };
    win->on_key = [win](const KeyEvent &e) {
        if (!e.pressed) return false;
        if (e.ctrl && (e.sym == 'f' || e.sym == 'F')) { g_root->search->focus(); return true; }
        if (e.sym == 0xffc2) { g.tick(); return true; }                                         // F5
        if (e.sym == 0xffff && !(win->focused() && win->focused()->as_editable()) && g_table && !g_table->selected.empty() && !sk::starts(g_table->selected, "h:")) { g.end_task(g_table->selected); return true; }   // Delete, also after a toolbar click
        if (e.sym == 0xff1b && win->focused() == g_root->search && !g_root->search->text().empty()) { g_root->search->set_text(""); g.set_filter(""); return true; }
        return false;
    };
    win->on_close = [] {
        g.closing = true;
        if (g.timer >= 0) Loop::get().cancel(g.timer);
        if (g.kwin_loaded) bus::kwin_script_unload("delay-taskmanager");
        unlink(kwin_path().c_str());
        return true;
    };
    sk::instance::listen(APP_ID, [](std::vector<std::string>, std::string token) { if (g_win) g_win->activate(token); });
    g_root->go(g.page);
    win->show();
    Loop::get().after(300, [] { start_window_tracking(); g.update_active(); });
    Loop::get().after(1500, [] { start_window_tracking(); g.update_active(); });
    int rc = app::run();
    if (g.kwin_loaded) if (sd_bus *b = bus::session()) sd_bus_flush(b);   // the unloadScript call goes out before the exit
    g.closing = true;
    sk::instance::release();
    return rc;
}
