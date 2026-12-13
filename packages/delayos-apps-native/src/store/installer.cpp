// 하는 일: installer.h 참고. 파이썬 syskit/installer.py 와 같은 명령·진행률·멈춤 감시·실패 문구를 내요.
//          libflatpak 은 dlopen 으로 설치할 때 처음 불러요 (없으면 flatpak 명령): 앱을 켤 때는 glib/ostree 를 올리지 않아요.
// 부르는 곳: store 앱 화면.
#include "installer.h"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <memory>
#include <poll.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>
#include "storeback.h"
#include "syskit.h"

namespace ds::store {
namespace {
const char *HELPER = "/usr/lib/delayos/delay-sys-helper";
using Clock = std::chrono::steady_clock;
double now_s() { return std::chrono::duration<double>(Clock::now().time_since_epoch()).count(); }

double stall_s() {
    std::string v = sk::env("DELAY_INSTALL_STALL");
    char *end = nullptr;
    double d = v.empty() ? 90 : strtod(v.c_str(), &end);
    if (v.empty() || end == v.c_str() || *end) d = 90;
    if (d == 0) d = 90;
    return std::max(5.0, d);
}
const double DEPLOY_S = 600.0;      // an operation at 100 %: unpacking and deploying need no network (slow disks)
std::string MSG_STALL() { return sk::tr("서버에서 응답이 없어 설치를 중단했습니다. 인터넷 연결을 확인한 뒤 다시 시도하세요."); }
std::string MSG_NET() { return sk::tr("서버에 연결하지 못했습니다. 인터넷 연결을 확인한 뒤 다시 시도하세요."); }
std::string MSG_OFFLINE() { return sk::tr("인터넷에 연결되어 있지 않습니다. 연결한 뒤 다시 시도하세요."); }
std::string MSG_SPACE() { return sk::tr("저장 공간이 부족합니다. 파일을 정리한 뒤 다시 시도하세요."); }
std::string MSG_LOCK() { return sk::tr("다른 설치나 업데이트가 진행 중입니다. 끝난 뒤 다시 시도하세요."); }
std::string MSG_AUTH() { return sk::tr("인증을 취소했어요"); }
std::string MSG_START() { return sk::tr("설치 프로그램을 시작하지 못했습니다."); }
std::string MSG_UPDATE_FIRST() { return sk::tr("먼저 시스템 업데이트가 필요합니다"); }

bool has_route() { return ds::store::back::online()["online"].b(); }

// TCP segments this PC has received (/proc/net/snmp, Tcp: InSegs): is any TCP data arriving at all?
long tcp_in() {
    std::vector<std::vector<std::string>> rows;
    for (auto &l : sk::lines(sk::read_file("/proc/net/snmp"))) if (sk::starts(l, "Tcp:")) rows.push_back(sk::split_ws(l));
    if (rows.size() < 2) return 0;
    for (size_t i = 0; i < rows[0].size(); i++)
        if (rows[0][i] == "InSegs") return i < rows[1].size() ? atol(rows[1][i].c_str()) : 0;
    return 0;
}

bool any_of_sub(const std::string &m, std::initializer_list<const char *> subs) {
    for (const char *s : subs) if (m.find(s) != std::string::npos) return true;
    return false;
}
} // namespace

// ------------------------------------------------------------------ text rules
std::string Installer::explain(const std::string &text) {
    std::string m = sk::lower(text);
    // _RE_SPACE
    bool space = any_of_sub(m, {"no space left", "not enough space", "not enough free space", "not enough disk space", "not enough free disk space",
                                "insufficient space", "disk quota exceeded"});
    if (!space) {
        size_t p = 0;
        while ((p = m.find("partition ", p)) != std::string::npos) {
            p += 10;
            size_t e = p;
            while (e < m.size() && !isspace((unsigned char)m[e])) e++;
            if (e > p && m.compare(e, 9, " too full") == 0) { space = true; break; }
        }
    }
    if (space) return MSG_SPACE();
    if (any_of_sub(m, {"unable to lock database", "could not lock database"})) return MSG_LOCK();
    bool net = false;
    for (const char *pre : {"could not ", "couldn't ", "couldnot ", "could n't ", "couldnt "})
        for (const char *w : {"resolve", "connect"})
            if (m.find(std::string(pre) + w) != std::string::npos) net = true;
    if (!net) net = any_of_sub(m, {"connection refused", "connection timed out", "connection reset", "timed out", "timeout", "network is unreachable",
                                   "name or service not known", "temporary failure in name resolution", "no route to host", "while fetching",
                                   "unable to load summary", "failed to connect", "failed retrieving file", "failed to synchronize",
                                   "error in the http2 framing", "ssl connect error"});
    return net ? MSG_NET() : "";
}

double Installer::line_fraction(const std::string &line, double before) {
    // \(\s*(\d+)/(\d+)\)\s+(installing|upgrading|removing|reinstalling)
    for (size_t p = line.find('('); p != std::string::npos; p = line.find('(', p + 1)) {
        size_t i = p + 1;
        while (i < line.size() && isspace((unsigned char)line[i])) i++;
        size_t a = i;
        while (i < line.size() && isdigit((unsigned char)line[i])) i++;
        if (i == a || i >= line.size() || line[i] != '/') continue;
        long cur = atol(line.substr(a, i - a).c_str());
        size_t b = ++i;
        while (i < line.size() && isdigit((unsigned char)line[i])) i++;
        if (i == b || i >= line.size() || line[i] != ')') continue;
        long tot = atol(line.substr(b, i - b).c_str());
        i++;
        size_t ws = i;
        while (i < line.size() && isspace((unsigned char)line[i])) i++;
        if (i == ws) continue;
        std::string rest = line.substr(i);
        if (sk::starts(rest, "installing") || sk::starts(rest, "upgrading") || sk::starts(rest, "removing") || sk::starts(rest, "reinstalling"))
            return 0.5 + 0.5 * (double)cur / (double)std::max(1L, tot);
    }
    // the last (\d{1,3})%
    long pc = -1;
    for (size_t i = 0; i < line.size(); i++) {
        if (line[i] != '%') continue;
        size_t s = i;
        while (s > 0 && isdigit((unsigned char)line[s - 1]) && i - s < 3) s--;
        if (s < i) pc = atol(line.substr(s, i - s).c_str());
    }
    if (pc >= 0) return std::min(1.0, pc / 100.0);
    if (line.find("downloading") != std::string::npos || line.find("Retrieving") != std::string::npos)
        return std::min(0.5, std::max(0.02, before + 0.03));
    return -1;
}

// ------------------------------------------------------------------ queue
Installer::Installer(ProgressCb p, FinishedCb f, ChangedCb c) : on_progress_(std::move(p)), on_finished_(std::move(f)), on_changed_(std::move(c)) {
    th_ = std::thread([this] { worker(); });
}
Installer::~Installer() {
    {
        std::lock_guard<std::mutex> lk(mu_);
        quit_ = true;
    }
    cv_.notify_all();
    th_.detach();       // a running job (pkexec, libflatpak) ends on its own
}
void Installer::install(const std::string &key, const std::string &source, const std::string &pkg) { enqueue({"install", key, source, pkg}); }
void Installer::remove(const std::string &key, const std::string &source, const std::string &pkg) { enqueue({"remove", key, source, pkg}); }
void Installer::update_all() { enqueue({"update", "__update__", "flathub", ""}); }
void Installer::restore_full() { enqueue({"install", "__edition__", "edition", ""}); }
void Installer::install_proton() { enqueue({"install", "__proton__", "proton", ""}); }
bool Installer::busy(const std::string &key) {
    std::lock_guard<std::mutex> lk(mu_);
    if (has_cur_ && cur_.key == key) return true;
    for (auto &j : queue_) if (j.key == key) return true;
    return false;
}
bool Installer::active() {
    std::lock_guard<std::mutex> lk(mu_);
    return has_cur_ || !queue_.empty();
}
double Installer::fraction(const std::string &key) {
    std::lock_guard<std::mutex> lk(mu_);
    auto it = state_.find(key);
    return it == state_.end() ? -1 : it->second;
}
void Installer::enqueue(Job j) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        if ((has_cur_ && cur_.key == j.key) || std::any_of(queue_.begin(), queue_.end(), [&](const Job &q) { return q.key == j.key; })) return;
        queue_.push_back(j);
        state_[j.key] = 0.0;
    }
    if (on_progress_) on_progress_(j.key, 0.0, sk::tr("대기 중"));
    if (on_changed_) on_changed_();
    cv_.notify_all();
}
void Installer::emit(const std::string &key, double frac, const std::string &text) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (!has_cur_ || cur_.key != key) return;       // a progress notice that arrives after the job ended is dropped
        state_[key] = frac;
    }
    if (on_progress_) on_progress_(key, frac, text);
}
void Installer::done(const std::string &key, bool ok, const std::string &msg) {
    // the count first: the refresh that "finished" starts must not get a list read before the job ended
    ds::store::back::jobs_done++;
    {
        std::lock_guard<std::mutex> lk(mu_);
        state_.erase(key);
        has_cur_ = false;
    }
    if (on_finished_) on_finished_(key, ok, msg);
    if (on_changed_) on_changed_();
}
void Installer::worker() {
    for (;;) {
        Job j;
        {
            std::unique_lock<std::mutex> lk(mu_);
            cv_.wait(lk, [&] { return quit_ || !queue_.empty(); });
            if (quit_) return;
            j = queue_.front();
            queue_.pop_front();
            cur_ = j;
            has_cur_ = true;
            state_[j.key] = 0.0;
        }
        // it runs now: "대기 중" is for jobs behind another one
        if (on_progress_) on_progress_(j.key, 0.0, sk::tr("준비 중"));
        run_job(j);         // ends with done()
    }
}

void Installer::run_job(const Job &j) {
    if (j.source == "flathub" && (j.kind == "install" || j.kind == "update") && !has_route()) {
        done(j.key, false, MSG_OFFLINE());      // libflatpak would answer "No such ref" (it could not look the app up)
        return;
    }
    if (j.source == "flathub" && j.kind == "install") { run_flatpak_install(j); return; }
    std::vector<std::string> argv;
    if (j.source == "flathub") {
        if (j.kind == "install") argv = {"flatpak", "install", "-y", "--noninteractive", "--system", "flathub", j.pkg};
        else if (j.kind == "remove") argv = {"flatpak", "uninstall", "-y", "--noninteractive", j.pkg};     // (no --system: a user-only app is found too)
        else argv = {"flatpak", "update", "-y", "--noninteractive"};
    } else if (j.source == "edition") {
        argv = {"pkexec", HELPER, "edition-full"};
    } else if (j.source == "proton") {
        argv = {"pkexec", HELPER, "proton-install"};
    } else {
        argv = {"pkexec", HELPER, j.kind == "install" ? "install" : "remove"};
        for (auto &p : sk::split_ws(j.pkg)) argv.push_back(p);      // one job may name several packages
    }
    run_process(j, argv);
}

// ------------------------------------------------------------------ process jobs
void Installer::run_process(const Job &j, const std::vector<std::string> &argv) {
    int out[2], err[2];
    if (pipe2(out, O_CLOEXEC) != 0 || pipe2(err, O_CLOEXEC) != 0) { done(j.key, false, MSG_START()); return; }
    pid_t pid = fork();
    if (pid < 0) { done(j.key, false, MSG_START()); return; }
    if (pid == 0) {
        dup2(out[1], 1);
        dup2(out[1], 2);
        int dn = open("/dev/null", O_RDONLY);
        if (dn >= 0) dup2(dn, 0);
        if (argv[0] == "flatpak") setenv("LC_ALL", "C", 1);     // the output is read by its English words
        std::vector<char *> a;
        for (auto &s : argv) a.push_back(const_cast<char *>(s.c_str()));
        a.push_back(nullptr);
        execvp(a[0], a.data());
        int e = errno;
        ssize_t w = write(err[1], &e, sizeof e);
        (void)w;
        _exit(127);
    }
    close(out[1]);
    close(err[1]);
    std::string buf, last;
    std::vector<std::string> tail;
    bool started = true;
    int status = 0;
    bool exited = false;
    auto handle = [&](const std::string &raw) {
        std::string line = sk::strip(raw);
        if (line.empty()) return;
        last = line;
        tail.push_back(line);
        if (tail.size() > 60) tail.erase(tail.begin());
        double before;
        {
            std::lock_guard<std::mutex> lk(mu_);
            auto it = state_.find(j.key);
            before = it == state_.end() ? 0 : it->second;
        }
        double f = line_fraction(line, before);
        if (f >= 0) emit(j.key, f, line);
    };
    auto feed = [&](const char *p, size_t n) {
        buf.append(p, n);
        size_t s = 0;
        for (size_t i = 0; i < buf.size(); i++) {
            if (buf[i] == '\r' || buf[i] == '\n') { handle(buf.substr(s, i - s)); s = i + 1; }
        }
        buf.erase(0, s);
    };
    fcntl(out[0], F_SETFL, O_NONBLOCK);
    for (;;) {
        struct pollfd pf = {out[0], POLLIN, 0};
        int r = poll(&pf, 1, 200);
        char b[4096];
        if (r > 0) {
            ssize_t n = read(out[0], b, sizeof b);
            if (n > 0) feed(b, (size_t)n);
        }
        if (!exited && waitpid(pid, &status, WNOHANG) == pid) exited = true;
        if (exited) {
            for (;;) { ssize_t n = read(out[0], b, sizeof b); if (n <= 0) break; feed(b, (size_t)n); }
            break;
        }
    }
    if (!buf.empty()) handle(buf);
    close(out[0]);
    int e = 0;
    if (read(err[0], &e, sizeof e) == (ssize_t)sizeof e) started = false;
    close(err[0]);
    if (!started) { done(j.key, false, MSG_START()); return; }
    int code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + (WIFSIGNALED(status) ? WTERMSIG(status) : 0);
    bool cancelled = argv[0] == "pkexec" && (code == 126 || code == 127);      // 126: the password prompt was dismissed
    std::string msg;
    if (code == 0) msg = last;
    else if (cancelled) msg = MSG_AUTH();
    else if (code == 3 && argv.back() == "proton-install") msg = MSG_OFFLINE();
    else if (code == 4 && argv.back() == "proton-install") msg = MSG_UPDATE_FIRST();      // the helper will not install on top of pending system updates
    else {
        // pacman's last line is the generic one: the reason is in an "error:" line before it
        std::string errl;
        for (auto &l : tail) { std::string lo = sk::lower(l); if (sk::starts(lo, "error") || sk::starts(lo, "warning: failed")) errl = l; }
        msg = explain(sk::join(tail, "\n"));
        if (msg.empty()) msg = errl.empty() ? last : errl;
    }
    done(j.key, code == 0, msg);
}

// ------------------------------------------------------------------ libflatpak (dlopen)
namespace {
struct GErr { unsigned domain; int code; char *message; };
struct GListN { void *data; GListN *next, *prev; };
using gp = void *;
struct Fp {
    bool ok = false;
    gp (*cancellable_new)();
    void (*cancellable_cancel)(gp);
    int (*cancellable_is_cancelled)(gp);
    unsigned long (*signal_connect)(gp, const char *, void (*)(), gp, gp, int);
    void (*object_unref)(gp);
    void (*error_free)(GErr *);
    void (*gfree)(gp);
    gp (*inst_new_system)(gp, GErr **);
    gp (*tr_new)(gp, gp, GErr **);
    void (*tr_no_interaction)(gp, int);
    gp (*fetch_ref)(gp, const char *, int, const char *, const char *, const char *, gp, GErr **);
    char *(*format_ref)(gp);
    int (*add_install)(gp, const char *, const char *, const char **, GErr **);
    GListN *(*get_ops)(gp);
    const char *(*op_ref)(gp);
    void (*prog_freq)(gp, unsigned);
    int (*prog_get)(gp);
    unsigned long long (*prog_bytes)(gp);
    int (*run)(gp, gp, GErr **);
    void (*glist_free)(GListN *);
};
Fp *fp_load() {
    static Fp f;
    static int tried = 0;
    if (tried) return f.ok ? &f : nullptr;
    tried = 1;
    void *fl = dlopen("libflatpak.so.0", RTLD_NOW | RTLD_GLOBAL);
    void *go = dlopen("libgobject-2.0.so.0", RTLD_NOW | RTLD_GLOBAL);
    void *gi = dlopen("libgio-2.0.so.0", RTLD_NOW | RTLD_GLOBAL);
    void *gl = dlopen("libglib-2.0.so.0", RTLD_NOW | RTLD_GLOBAL);
    if (!fl || !go || !gi || !gl) return nullptr;
    bool bad = false;
    auto S = [&](void *h, const char *n) { void *p = dlsym(h, n); if (!p) bad = true; return p; };
#define L(field, h, name) f.field = reinterpret_cast<decltype(f.field)>(S(h, name))
    L(cancellable_new, gi, "g_cancellable_new"); L(cancellable_cancel, gi, "g_cancellable_cancel");
    L(cancellable_is_cancelled, gi, "g_cancellable_is_cancelled"); L(signal_connect, go, "g_signal_connect_data");
    L(object_unref, go, "g_object_unref"); L(error_free, gl, "g_error_free"); L(gfree, gl, "g_free");
    L(inst_new_system, fl, "flatpak_installation_new_system"); L(tr_new, fl, "flatpak_transaction_new_for_installation");
    L(tr_no_interaction, fl, "flatpak_transaction_set_no_interaction"); L(fetch_ref, fl, "flatpak_installation_fetch_remote_ref_sync");
    L(format_ref, fl, "flatpak_ref_format_ref"); L(add_install, fl, "flatpak_transaction_add_install");
    L(get_ops, fl, "flatpak_transaction_get_operations"); L(op_ref, fl, "flatpak_transaction_operation_get_ref");
    L(prog_freq, fl, "flatpak_transaction_progress_set_update_frequency"); L(prog_get, fl, "flatpak_transaction_progress_get_progress");
    L(prog_bytes, fl, "flatpak_transaction_progress_get_bytes_transferred"); L(run, fl, "flatpak_transaction_run");
    L(glist_free, gl, "g_list_free");
#undef L
    f.ok = !bad;
    return f.ok ? &f : nullptr;
}

// the shared state of one libflatpak install: the job thread, the watchdog and the callbacks
struct Ctx {
    Fp *fp = nullptr;
    gp cancel = nullptr;
    std::mutex mu;
    double t = 0;                   // when something last moved
    std::string sig;                // what the progress looked like then
    double limit = 90;
    std::atomic<bool> stalled{false}, over{false};
    std::string operr, lookup;
    int ops = 1, idx = 0;
    std::string key;
    std::function<void(double, const std::string &)> progress;
    // the job's one answer
    std::mutex amu;
    std::condition_variable acv;
    bool answered = false, ok = false;
    std::string msg;

    void moved(const std::string &s = "", bool has_sig = false, double lim = -1) {
        std::lock_guard<std::mutex> lk(mu);
        if (!has_sig || s != sig) { sig = s; t = now_s(); }
        limit = lim < 0 ? stall_s() : lim;
    }
    void finish(bool k, const std::string &m) {
        {
            std::lock_guard<std::mutex> lk(amu);
            if (answered) return;
            answered = true; ok = k; msg = m;
        }
        over = true;
        acv.notify_all();
    }
};
struct OpCtx { Ctx *c; std::string name; };

int cb_ready(gp tr, gp u) {
    Ctx *c = (Ctx *)u;
    int n = 0;
    GListN *ops = c->fp->get_ops(tr);
    for (GListN *p = ops; p; p = p->next) n++;
    c->fp->glist_free(ops);
    c->ops = std::max(1, n);
    c->moved();
    return 1;
}
void cb_changed(gp pr, gp u) {
    OpCtx *o = (OpCtx *)u;
    Ctx *c = o->c;
    int pct = c->fp->prog_get(pr);
    double frac = (c->idx + pct / 100.0) / c->ops;
    c->moved(sk::fmt("%d,%d,%llu", c->idx, pct, c->fp->prog_bytes(pr)), true, pct >= 100 ? DEPLOY_S : stall_s());
    c->progress(frac, sk::fmt("%s %d%%", o->name.c_str(), pct));
}
void cb_new_op(gp tr, gp op, gp prog, gp u) {
    Ctx *c = (Ctx *)u;
    std::string ref = c->fp->op_ref(op) ? c->fp->op_ref(op) : "";
    GListN *ops = c->fp->get_ops(tr);
    int i = 0;
    for (GListN *p = ops; p; p = p->next, i++) {
        const char *r = c->fp->op_ref(p->data);
        if (r && ref == r) { c->idx = i; break; }
    }
    c->fp->glist_free(ops);
    auto parts = sk::split(ref, '/');
    c->moved(sk::fmt("op%d", c->idx), true);
    OpCtx *o = new OpCtx{c, parts.size() > 1 ? parts[1] : ref};     // one small record per operation, freed with the process
    c->fp->prog_freq(prog, 300);
    c->fp->signal_connect(prog, "changed", reinterpret_cast<void (*)()>(cb_changed), o, nullptr, 0);
}
int cb_op_error(gp, gp, GErr *err, int, gp u) {
    Ctx *c = (Ctx *)u;
    c->operr = err && err->message ? err->message : "";
    return 0;
}
} // namespace

void Installer::run_flatpak_install(const Job &j) {
    Fp *fp = fp_load();
    if (!fp) {      // libflatpak cannot be loaded: the flatpak CLI
        run_process(j, {"flatpak", "install", "-y", "--noninteractive", "--system", "flathub", j.pkg});
        return;
    }
    auto c = std::make_shared<Ctx>();
    c->fp = fp;
    c->key = j.key;
    c->t = now_s();
    c->limit = stall_s();
    c->progress = [this, key = j.key](double f, const std::string &t) { emit(key, f, t); };
    c->cancel = fp->cancellable_new();
    std::string app_id = j.pkg;
    struct utsname u;
    std::string arch = uname(&u) == 0 ? u.machine : "x86_64";
    // the job runs in its own thread: a blocking libflatpak call (name lookup on a dead network) cannot be interrupted;
    // the watchdog answers the job and the queue goes on, that thread ends on its own
    std::thread([c, app_id, arch] {
        Fp *fp = c->fp;
        std::thread([c] {      // watchdog: looks every 2 s; data arriving on the network is slow, not stalled
            long rx = tcp_in();
            while (!c->over.load()) {
                for (int i = 0; i < 20 && !c->over.load(); i++) usleep(100 * 1000);
                if (c->over.load()) break;
                long now_rx = tcp_in();
                {
                    std::lock_guard<std::mutex> lk(c->mu);
                    if (now_rx - rx >= 3) c->t = now_s();
                }
                rx = now_rx;
                bool stall;
                {
                    std::lock_guard<std::mutex> lk(c->mu);
                    stall = now_s() - c->t > c->limit;
                }
                if (stall) {
                    c->stalled = true;
                    c->fp->cancellable_cancel(c->cancel);
                    // the first step (a blocking lookup) may not end after the cancel: answer the job after 12 s anyway
                    for (int i = 0; i < 120 && !c->over.load(); i++) usleep(100 * 1000);
                    if (!c->over.load()) c->finish(false, MSG_STALL());
                    return;
                }
            }
        }).detach();
        GErr *err = nullptr;
        gp inst = fp->inst_new_system(c->cancel, &err);
        gp tr = inst && !err ? fp->tr_new(inst, c->cancel, &err) : nullptr;
        std::string ref = "app/" + app_id + "/" + arch + "/stable";
        auto fail = [&](GErr *e) {
            std::string msg = e && e->message ? e->message : "";
            if (c->stalled) c->finish(false, MSG_STALL());
            else if (sk::lower(msg).find("already installed") != std::string::npos) c->finish(true, "");
            else {
                std::string x = Installer::explain(msg + "\n" + c->operr + "\n" + c->lookup);
                c->finish(false, !x.empty() ? x : !c->operr.empty() ? c->operr : msg);
            }
            if (e) fp->error_free(e);
        };
        if (!tr) { fail(err); return; }
        fp->tr_no_interaction(tr, 1);
        {
            GErr *e2 = nullptr;
            gp rr = fp->fetch_ref(inst, "flathub", 0 /* APP */, app_id.c_str(), arch.c_str(), nullptr, c->cancel, &e2);
            if (rr && !e2) {
                char *r = fp->format_ref(rr);
                if (r) { ref = r; fp->gfree(r); }
                fp->object_unref(rr);
            } else if (e2) {
                if (fp->cancellable_is_cancelled(c->cancel)) { fail(e2); return; }
                c->lookup = e2->message ? e2->message : "";    // why the look-up failed (a network error says more than "No such ref")
                fp->error_free(e2);
            }
        }
        c->moved();
        GErr *e3 = nullptr;
        fp->add_install(tr, "flathub", ref.c_str(), nullptr, &e3);
        if (e3) { fail(e3); return; }
        fp->signal_connect(tr, "ready", reinterpret_cast<void (*)()>(cb_ready), c.get(), nullptr, 0);
        fp->signal_connect(tr, "new-operation", reinterpret_cast<void (*)()>(cb_new_op), c.get(), nullptr, 0);
        fp->signal_connect(tr, "operation-error", reinterpret_cast<void (*)()>(cb_op_error), c.get(), nullptr, 0);
        if (fp->cancellable_is_cancelled(c->cancel)) { c->finish(false, MSG_STALL()); return; }     // given up while stuck: nothing is installed after the answer
        GErr *e4 = nullptr;
        int okrun = fp->run(tr, c->cancel, &e4);
        if (okrun && !e4) c->finish(true, "");
        else fail(e4);
    }).detach();
    {
        std::unique_lock<std::mutex> lk(c->amu);
        c->acv.wait(lk, [&] { return c->answered; });
    }
    c->over = true;
    done(j.key, c->ok, c->msg);
}

} // namespace ds::store
