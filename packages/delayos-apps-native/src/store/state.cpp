// 하는 일: 스토어 상태 (화면 이동, 설치 작업, 설치된 앱 목록, 알림). main.qml 의 win / store 부분이에요.
// 부르는 곳: store/*.cpp
#include "state.h"
#include <algorithm>
#include <cmath>
#include "core/loop.h"
#include "core/proc.h"
#include "ui/app.h"
#include "ui/window.h"
#include "uikit.h"
#include "linuxapps.h"

namespace ds::store::ui {

std::string T(std::string_view ko) { return sk::tr(ko); }
static std::string rep(std::string s, const char *k, const std::string &v) {
    size_t p = s.find(k);
    if (p != std::string::npos) s.replace(p, 2, v);
    return s;
}
std::string T1(std::string_view ko, const std::string &a) { return rep(T(ko), "%1", a); }
std::string T2(std::string_view ko, const std::string &a, const std::string &b) { return rep(rep(T(ko), "%1", a), "%2", b); }

std::string fmt_size(double b) {
    if (b <= 0) return "";
    if (b >= 1073741824.0) return sk::fmt("%.1f GB", b / 1073741824.0);
    return sk::fmt("%ld MB", std::max(1L, (long)std::lround(b / 1048576.0)));
}
static bool own_repo(const std::string &pkg) { return pkg.find("delayos") != std::string::npos; }
std::string src_words(const std::string &s, const std::string &pkg) {
    if (s == "flathub") return T("Flathub에서 제공");
    if (s == "repo") return own_repo(pkg) ? T("DelayOS 저장소에서 제공") : T("Arch Linux 저장소에서 제공");
    if (s == "engine") return T("딜레이엔진으로 실행");
    if (s == "web") return T("웹에서 실행 · 브라우저 필요");
    if (s == "aur") return T("AUR에서 제공");
    return "";
}
std::string src_short(const std::string &s, const std::string &pkg) {
    if (s == "flathub") return "Flathub";
    if (s == "repo") return own_repo(pkg) ? T("DelayOS 저장소") : T("Arch Linux 저장소");
    if (s == "engine") return T("딜레이엔진");
    if (s == "web") return T("웹");
    if (s == "aur") return "AUR";
    return "";
}
std::string join_nonempty(const std::vector<std::string> &v, const char *sep) {
    std::string o;
    for (auto &s : v) if (!s.empty()) { if (!o.empty()) o += sep; o += s; }
    return o;
}

ds::Color hex_color(const char *hex, float a) {
    unsigned v = (unsigned)strtoul(hex[0] == '#' ? hex + 1 : hex, nullptr, 16);
    return ds::Color::rgb(v, a);
}

State &State::get() { static State s; return s; }

bool State::wants_proton(const std::string &id) const {
    return need_proton() && (id == "com.valvesoftware.Steam" || id == "net.lutris.Lutris" || id == "com.heroicgameslauncher.hgl");
}
void State::load_choice() {
    auto f = [](const char *k) { return sk::kread("delayosrc", "AppChoice", k, "") != "false"; };
    chosen.windows = f("Windows"); chosen.android = f("Android"); chosen.linuxapps = f("Linux"); chosen.mac = f("Mac");
}

// ---- navigation ----
void State::go(View v) {
    if (v == view) return;
    history.push_back(view);
    if (history.size() > 30) history.erase(history.begin());
    view = v;
    if (nav_changed) nav_changed();
}
void State::pick(View v) {
    if (set_search_text) set_search_text("");
    history.clear();
    view = v;
    if (nav_changed) nav_changed();
}
void State::open_app(const std::string &id) {
    app_id = id;
    emit("app", id);
    if (view != View::App) go(View::App);
    else if (nav_changed) nav_changed();
}
void State::back() {
    if (history.empty()) { view = View::Home; if (nav_changed) nav_changed(); return; }
    View v = history.back();
    history.pop_back();
    if (v == View::Search && sk::strip(search_text ? search_text() : "").empty())
        v = history.empty() ? View::Home : history.back();
    view = v;
    if (nav_changed) nav_changed();
}
void State::handle_args(const std::vector<std::string> &a) {
    if (a.empty()) return;
    const std::string &a0 = a[0];
    if (a0 != "--search" && set_search_text) set_search_text("");
    if (a0 == "--installed" || a0 == "--updates") pick(View::Installed);
    else if (a0 == "--windows") pick(View::Windows);
    else if (a0 == "--games") { game_id = a.size() > 1 ? a[1] : ""; pick(View::Games); emit("game", game_id); }
    else if (a0 == "--mac") pick(View::Mac);
    else if (a0 == "--linux") pick(View::Linux);
    else if (a0 == "--search" && a.size() > 1) { if (set_search_text) set_search_text(a[1]); }
    else if (a0 == "--linux-file" && a.size() > 1) {
        std::string f = a[1];
        if (sk::starts(f, "file://")) f = f.substr(7);
        emit("linuxfile", f);
    } else if (!a0.empty() && a0[0] != '-') {
        std::string id = a0;
        if (sk::starts(id, "appstream:")) { id = id.substr(10); while (!id.empty() && id[0] == '/') id.erase(0, 1); }
        if (sk::ends(id, ".desktop")) id = id.substr(0, id.size() - 8);
        open_app(id);
    }
}

// pkgs.support_add: a support installed after 앱 지원 left it out is chosen again, and the Start menu entry
// that this choice hid (the copy marked X-DelayOS-HiddenBy=delay-welcome) goes
static void support_add(const std::string &kind) {
    if (kind != "Windows" && kind != "Android" && kind != "Linux" && kind != "Mac") return;
    if (sk::kread("delayosrc", "AppChoice", kind, "") != "false") return;
    sk::work::run([kind] {
        sk::kwrite("delayosrc", "AppChoice", kind, "true");
        if (kind == "Android") {
            std::string mine = sk::data_home() + "/applications/org.delayos.AndroidApps.desktop";
            std::string t = sk::read_file(mine);
            if (t.find("X-DelayOS-HiddenBy=delay-welcome") != std::string::npos) std::remove(mine.c_str());
        }
        sk::sh({"kbuildsycoca6"}, 60);
    }, [] { S().load_choice(); S().emit("choice"); });
}

// ---- installed apps ----
bool State::is_installed(const Json &a) const {
    const std::string &id = a["id"].s();
    if (id.empty()) return false;
    const std::string &src = a["source"].s();
    if (src == "engine" || src == "web") return false;
    auto o = override_.find(id);
    if (o != override_.end()) return o->second;
    if (a.has("installed") && !a["installed"].is_null()) return a["installed"].truthy();
    if (src == "flathub") return inst_flatpak.count(sk::lower(a["pkg"].s())) > 0;
    return inst_repo.count(a["pkg"].s()) > 0;
}
void State::refresh_installed() {
    auto cur = std::make_shared<ds::store::back::Installed>();
    sk::work::run([cur] { *cur = ds::store::back::installed_set(); },
                  [this, cur] { inst_flatpak = cur->flatpak; inst_repo = cur->repo; changed(); });
}

void State::set_job(const std::string &k, const JobState *v) {
    if (v) jobs[k] = *v; else jobs.erase(k);
    changed();
}
int State::n_activity() const {
    int n = 0;
    for (auto &kv : jobs) if (!sk::starts(kv.first, "__")) n++;
    if (jobs.count("__update__")) n++;
    return n;
}
int State::n_installs() const {
    int n = n_activity();
    for (auto &kv : jobs) if (removing.count(kv.first)) n--;
    return n;
}

void State::install(const Json &a) {
    const std::string id = a["id"].s();
    if (id.empty()) return;
    const std::string &src = a["source"].s();
    if (src == "web") { if (!a["url"].s().empty()) ds::proc::open_uri(a["url"].s()); return; }
    if (src == "engine") { engine_install(a); return; }
    if (src == "aur") {
        std::vector<std::string> argv = {"konsole", "--hold", "-e", "/usr/lib/delayos/delay-aur"};
        std::string pk = a["pkgs"].truthy() ? a["pkgs"].s() : a["pkg"].s();
        for (auto &p : sk::split(pk, ' ')) if (!p.empty()) argv.push_back(p);
        sk::detach(argv);
        return;
    }
    if (inst_->busy(id)) return;
    key_src[id] = a;
    removing.erase(id);
    JobState j{0, T("대기 중")};
    set_job(id, &j);
    inst_->install(id, src, a["pkgs"].truthy() ? a["pkgs"].s() : a["pkg"].s());
}
void State::engine_install(const Json &a) {
    const std::string id = a["id"].s();
    if (jobs.count(id)) return;
    key_src[id] = a;
    JobState j{0, T("내려받는 중")};
    set_job(id, &j);
    eng_busy++;
    auto plan = std::make_shared<Json>();
    sk::work::run([plan, id] { *plan = ds::store::back::engine_plan(id); }, [this, plan, id] {
        if (!(*plan)["argv"].truthy()) {
            set_job(id, nullptr); eng_busy--;
            toast(T("설치 파일을 내려받지 못했습니다"), "g:cross");
            quit_if_idle();
            return;
        }
        eng_dest[id] = (*plan)["dest"].s();
        std::vector<std::string> argv;
        for (auto &x : (*plan)["argv"].items()) argv.push_back(x.s());
        sk::work::spawn(argv, [this, id](std::string_view line) {
            // NN.N% → the download bar
            size_t i = 0; double v = -1;
            std::string l(line);
            for (i = 0; i < l.size(); i++) {
                if (l[i] == '%') {
                    size_t b = i;
                    while (b > 0 && (isdigit((unsigned char)l[b - 1]) || l[b - 1] == '.')) b--;
                    if (b < i) v = atof(l.substr(b, i - b).c_str());
                }
            }
            if (v >= 0 && jobs.count(id)) { JobState j{std::min(1.0, v / 100.0), T("내려받는 중")}; set_job(id, &j); }
        }, [this, id](int rc) {
            Json a = key_src[id];
            std::string dest = eng_dest[id];
            set_job(id, nullptr);
            eng_busy = std::max(0, eng_busy - 1);
            if (rc == 0 && !dest.empty()) {
                sk::detach({"delay-open", dest});
                toast(T1("%1 설치 프로그램을 딜레이엔진에서 엽니다", a["name"].truthy() ? a["name"].s() : id), "g:check");
            } else toast(T("설치 파일을 내려받지 못했습니다"), "g:cross");
            quit_if_idle();
        });
    });
}
void State::remove(const Json &a) {
    const std::string id = a["id"].s();
    if (inst_->busy(id)) return;
    key_src[id] = a;
    removing.insert(id);
    JobState j{0, T("제거 중")};
    set_job(id, &j);
    inst_->remove(id, a["source"].s(), a["pkg"].s());
}
void State::remove_any(const Json &a) {
    const Json &alt = a["alt"];
    auto fp = [&](const std::string &p) { return inst_flatpak.count(sk::lower(p)) > 0; };
    auto with = [&](const std::string &src, const std::string &pkg) {
        Json b = a; b.set("source", src); b.set("pkg", pkg); return b;
    };
    if (alt.is_obj() && alt["source"].s() == "flathub" && a["source"].s() != "flathub" && fp(alt["pkg"].s()) && !inst_repo.count(a["pkg"].s()))
        remove(with("flathub", alt["pkg"].s()));
    else if (a["source"].s() == "flathub" && alt.is_obj() && !fp(a["pkg"].s()))
        remove(with(alt["source"].s(), alt["pkg"].s()));
    else remove(a);
}
void State::launch(const Json &a) {
    if (a["source"].s() == "web") { if (!a["url"].s().empty()) ds::proc::open_uri(a["url"].s()); return; }
    auto r = std::make_shared<Json>();
    std::string id = a["id"].s(), src = a["source"].s(), pkg = a["pkg"].s();
    sk::work::run([r, id, src, pkg] { *r = ds::store::back::launch_argv(id, src, pkg); }, [r] {
        if (!r->is_arr()) return;
        std::vector<std::string> argv;
        for (auto &x : r->items()) argv.push_back(x.s());
        if (!argv.empty()) sk::detach(argv);
    });
}
void State::install_proton() {
    if (jobs.count("__proton__")) return;
    JobState j{0, T("대기 중")};
    set_job("__proton__", &j);
    inst_->install_proton();
}
void State::restore_full() {
    if (jobs.count("__edition__")) return;
    JobState j{0, T("대기 중")};
    set_job("__edition__", &j);
    inst_->restore_full();
}
void State::update_all() {
    JobState j{0, ""};
    set_job("__update__", &j);
    inst_->update_all();
}

bool State::busy_now() { return (inst_ && inst_->active()) || lx_busy || lx_file_busy || eng_busy > 0; }
void State::quit_if_idle() { if (close_when_idle && !busy_now()) ds::ui::app::quit(0); }

void State::init_installer() {
    inst_ = std::make_unique<ds::store::Installer>(
        [this](const std::string &key, double frac, const std::string &text) {
            sk::work::run([] {}, [this, key, frac, text] {
                JobState j{frac, removing.count(key) ? T("제거 중") : text};
                if (jobs.count(key) || true) set_job(key, &j);
            });
        },
        [this](const std::string &key, bool ok, const std::string &msg) {
            sk::work::run([] {}, [this, key, ok, msg] {
                bool was_remove = removing.count(key) > 0;
                removing.erase(key);
                set_job(key, nullptr);
                refresh_installed();
                if (key == "__edition__" || key == "__proton__" || key == "__linuxsupport__" || key == "com.valvesoftware.Steam") load_edition();
                std::string why = msg.empty() ? "" : ": " + msg.substr(0, 80);
                Json a = key_src.count(key) ? key_src[key] : Json::obj();
                if (ok && !was_remove) {
                    std::string ks = sk::lower(key + " " + a["pkg"].s());
                    std::string kind = (key == "__linuxsupport__" || ks.find("distrobox") != std::string::npos) ? "Linux"
                        : ks.find("waydroid") != std::string::npos ? "Android"
                        : (ks.find("wine") != std::string::npos ? "Windows" : "");
                    if (!kind.empty()) support_add(kind);
                }
                last_ok = ok;
                emit("finished", key);
                if (key == "__edition__") { toast(ok ? T("모두 설치했습니다. 이제 Full 구성입니다.") : T("모두 설치하지 못했습니다") + why, ok ? "g:check" : "g:cross"); quit_if_idle(); return; }
                if (key == "__proton__") {
                    toast(ok ? T("Proton을 설치했습니다. Steam에서 Windows용 게임을 실행할 수 있습니다.") : T("Proton을 설치하지 못했습니다") + why, ok ? "g:check" : "g:cross");
                    if (!ok && msg == T("먼저 시스템 업데이트가 필요합니다")) pick(View::Installed);     // the Library page is where the updates are
                    quit_if_idle();
                    return;
                }
                if (key == "__linuxsupport__") { if (!ok) toast(T("Linux 앱 지원을 설치하지 못했습니다") + why, "g:cross"); quit_if_idle(); return; }
                if (key == "__update__") { toast(ok ? T("앱을 모두 업데이트했습니다") : T("업데이트하지 못했습니다"), ok ? "g:check" : "g:cross"); quit_if_idle(); return; }
                if (ok) {
                    override_[key] = !was_remove;
                    std::string nm = a["name"].truthy() ? a["name"].s() : key;
                    toast(T1(!was_remove ? "%1 설치 완료" : "%1 제거됨", nm), "g:check");
                } else toast(T("작업을 완료하지 못했습니다") + (msg.empty() ? "" : ": " + msg.substr(0, 60)), "g:cross");
                changed();
                quit_if_idle();
            });
        },
        [this] { sk::work::run([] {}, [this] { quit_if_idle(); }); });
}

// ---- data ----
void State::check_net() {
    auto r = std::make_shared<Json>();
    sk::work::run([r] { *r = ds::store::back::online(); }, [this, r] {
        bool off = (*r)["online"].is_null() ? false : !(*r)["online"].b(true);
        if (off != offline) { offline = off; emit("net"); }
    });
}
void State::load_edition() {
    auto r = std::make_shared<Json>();
    sk::work::run([r] { *r = ds::store::back::edition(); }, [this, r] {
        if ((*r)["edition"].truthy() && !(*r == ed)) { ed = *r; emit("edition"); changed(); }
    });
}
void State::load_home() {
    auto r = std::make_shared<Json>();
    sk::work::run([r] { *r = ds::store::back::home(); }, [this, r] {
        if ((*r)["categories"].truthy()) { home_data = *r; emit("home"); }
    });
}
std::string gn(const std::string &n);
void State::toast(const std::string &text, const std::string &glyph) { if (win) win->toast(text, gn(glyph)); }

// ---- listeners ----
int State::on_change(std::function<void()> f) { int id = next_++; chg_[id] = std::move(f); return id; }
void State::off_change(int id) { chg_.erase(id); }
int State::on_event(const std::string &what, std::function<void(const std::string &)> f) { int id = next_++; ev_[id] = {what, std::move(f)}; return id; }
void State::off_event(int id) { ev_.erase(id); }
void State::emit(const std::string &what, const std::string &arg) {
    std::vector<std::function<void(const std::string &)>> fs;
    for (auto &kv : ev_) if (kv.second.what == what) fs.push_back(kv.second.f);
    for (auto &f : fs) f(arg);
}
void State::changed() {
    if (dirty_) return;
    dirty_ = true;
    // one pass per loop turn however many jobs report at once
    ds::Loop::get().defer([this] {
        dirty_ = false;
        std::vector<std::function<void()>> fs;
        for (auto &kv : chg_) fs.push_back(kv.second);
        for (auto &f : fs) f();
        if (win && win->root()) win->root()->update();
    });
}

void call(const Alive &owner, std::function<Json()> bg, std::function<void(const Json &)> fg) {
    call(std::move(bg), [fl = owner.flag, fg = std::move(fg)](const Json &r) { if (*fl) fg(r); });
}
void call(std::function<Json()> bg, std::function<void(const Json &)> fg) {
    auto r = std::make_shared<Json>();
    sk::work::run([r, bg = std::move(bg)] { *r = bg(); }, [r, fg = std::move(fg)] { fg(*r); });
}

} // namespace ds::store::ui
