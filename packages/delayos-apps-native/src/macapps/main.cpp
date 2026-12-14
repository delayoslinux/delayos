// 하는 일: 'Mac 앱' 창(delay-macapps FILE)의 C++ 판이에요. Mac용 파일이 어떤 앱인지 보여 주고, Linux 버전 > 기본 기능 >
//          제작사 Linux 빌드 > 대체 앱 > Windows 버전 > 웹 버전 > Darling(명령줄만) 순서로 안내해요. Mac 코드는 실행하지 않아요.
// 부르는 곳: /usr/bin/delay-macapps 가 /usr/lib/delayos/delay-macapps-native 를 실행해요 (DELAY_APPS_PY=1 이면 파이썬/QML 판).
//          --json FILE 은 분석 결과를 찍어요 (시험용, 파이썬 판과 같은 모양).
#include <unistd.h>
#include <sys/stat.h>
#include <algorithm>
#include <cstdio>
#include <map>
#include <memory>
#include "../common/syskit.h"
#include "../common/uikit.h"
#include "../store/installer.h"
#include "../store/storeback.h"
#include "core/dbus.h"
#include "core/loop.h"
#include "gfx/image.h"
#include "macback.h"
#include "ui/app.h"
#include "ui/controls.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "wl/wl.h"

using namespace ds;
using namespace ds::ui;
using sk::Json;
using sk::tr;

namespace {
constexpr const char *kAppId = "org.delayos.MacApps";
Window *g_win = nullptr;
const theme::T &th() { return theme::get(); }
std::string arg(std::string s, const std::string &a) { return sk::replace_all(std::move(s), "%1", a); }
std::string utf8_prefix(const std::string &s, size_t chars) {
    size_t i = 0, n = 0;
    while (i < s.size() && n < chars) { unsigned char c = s[i]; i += c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4; n++; }
    return s.substr(0, std::min(i, s.size()));
}

// ---------------------------------------------------------------- SAppIcon: a file, a theme icon or an http image (cached)
std::map<std::string, std::string> g_url_cache;   // url -> local file ("" while loading)
class AppIcon : public Widget {
public:
    AppIcon(std::string src, std::string fallback, float size) : src_(std::move(src)), fb_(std::move(fallback)) { fixed_w = fixed_h = size; valign = Align::Center; }
    void paint(Canvas &c, const Rect &) override {
        std::string s = src_;
        if (sk::starts(s, "http")) s = url_file(s);
        struct stat st{};
        if (s.empty() || (s[0] == '/' && stat(s.c_str(), &st) != 0)) s = fb_;
        draw_icon(c, s, rect);
    }
private:
    std::string src_, fb_;
    std::string url_file(const std::string &u) {
        auto it = g_url_cache.find(u);
        if (it != g_url_cache.end()) return it->second;
        std::string dir = sk::home() + "/.cache/delayos/store/img";
        char name[32];
        snprintf(name, sizeof name, "%016zx", std::hash<std::string>{}(u));
        std::string path = dir + "/" + name;
        struct stat st{};
        if (stat(path.c_str(), &st) == 0 && st.st_size > 0) return g_url_cache[u] = path;
        g_url_cache[u] = "";
        sk::mkdirs(dir);
        std::string tmp = path + ".part";
        sk::work::spawn({"curl", "-fsSL", "--max-time", "30", "-o", tmp, u}, [](std::string_view) {}, [u, tmp, path](int rc) {
            if (rc == 0 && std::rename(tmp.c_str(), path.c_str()) == 0) g_url_cache[u] = path; else std::remove(tmp.c_str());
            if (g_win) g_win->invalidate();
        });
        return "";
    }
};

// a rounded panel: Theme.card (cards) or a faint fill (candidates)
class Panel : public Box {
public:
    Panel(Dir d, float sp, float radius, bool faint) : Box(d, sp), r_(radius), faint_(faint) {}
    void paint(Canvas &c, const Rect &dirty) override {
        c.round(rect, r_, faint_ ? (th().dark ? Color::white(.04f) : Color::black(.03f)) : th().card());
        Box::paint(c, dirty);
    }
private:
    float r_;
    bool faint_;
};

// the 20 px verdict dot with its glyph
class Dot : public Widget {
public:
    Dot(Color col, std::string glyph) : col_(col), g_(std::move(glyph)) { fixed_w = fixed_h = 20; valign = Align::Center; }
    void paint(Canvas &c, const Rect &) override {
        c.round(rect, 10, col_);
        std::string n = "/usr/share/delayos/apps/syskit/qml/DelaySys/glyphs/" + g_ + ".svg";
        int px = int(std::lround(12 * c.scale()));
        if (pixman_image_t *img = icon::get(n, px)) c.mask(img, int(std::lround((rect.x + 4) * c.scale())), int(std::lround((rect.y + 4) * c.scale())), Color::white(1));
    }
private:
    Color col_;
    std::string g_;
};

// accent text that acts as a link (the footer)
class Link : public Label {
public:
    Link(std::string text, std::function<void()> fn) : Label(std::move(text), 12), fn_(std::move(fn)) { color = th().accent; }
    void on_click(float, float, int) override { if (fn_) fn_(); }
    bool on_press(float, float, int b) override { return b == 0x110; }
    uint32_t cursor_shape() const override { return 4; }   // wp_cursor_shape pointer
private:
    std::function<void()> fn_;
};

struct Job { double frac = 0; std::string text; };

class Dlg {
public:
    Box *body = nullptr;
    std::string file_arg;
    Json info, entry, similar = Json::arr();
    std::string verdict = "loading";   // loading | linux | builtin | link | alt | win | web | cli | searching | none | unknown
    std::map<std::string, Job> jobs;
    std::map<std::string, bool> done;
    bool why = false;
    std::unique_ptr<ds::store::Installer> inst;
    struct CandW { Label *sub; ProgressBar *bar; Button *btn; Json c; };
    std::map<std::string, std::vector<CandW>> cands;   // pkg -> its rows (an app can be listed twice)

    void start() {
        inst = std::make_unique<ds::store::Installer>(
            [this](const std::string &key, double frac, const std::string &text) {
                sk::work::run([] {}, [this, key, frac, text] { jobs[key] = {frac, text}; update_cand(key); });
            },
            [this](const std::string &key, bool ok, const std::string &msg) {
                sk::work::run([] {}, [this, key, ok, msg] {
                    jobs.erase(key);
                    if (ok) { done[key] = true; g_win->toast(tr("설치했습니다"), "check"); }
                    else g_win->toast(tr("설치하지 못했습니다") + (msg.empty() ? "" : ": " + utf8_prefix(msg, 60)), "cross");
                    rebuild();
                });
            },
            [] {});
        rebuild();
        // first the file; an app that is not in the table is looked up once more in the Store by name
        std::string f = file_arg;
        sk::work::run([this, f] { info = ds::mac::analyze(f); }, [this] {
            if (info["entry"].is_obj()) { entry = info["entry"]; verdict = info["verdict"].s(); rebuild(); return; }
            if (info["verdict"].s() == "cli") { verdict = "cli"; rebuild(); return; }
            verdict = "searching";
            rebuild();
            std::string nm = info["appName"].s();
            auto res = std::make_shared<Json>();
            sk::work::run([res, nm] { *res = ds::mac::store_search(nm); }, [this, res, nm] {
                const Json &s = *res;
                if (s["exact"].size()) {
                    entry = Json::obj({{"name", nm}, {"linux", s["exact"]}, {"alt", Json::arr()}, {"note", ""}, {"win", ""}, {"web", ""}, {"link", ""}, {"guessed", true}});
                    verdict = "linux";
                } else {
                    similar = s["similar"].is_arr() ? s["similar"] : Json::arr();
                    verdict = "none";
                }
                rebuild();
            });
        });
    }

    bool installed(const Json &c) const { auto it = done.find(c["pkg"].s()); return c["installed"].b() || (it != done.end() && it->second); }
    static std::string source_label(const Json &c) {
        std::string s = c["source"].s();
        return s == "flathub" ? "Flathub" : s == "aur" ? tr("AUR · 터미널에서 설치합니다") : tr("DelayOS 저장소");
    }
    void install(const Json &c) {
        if (c["source"].s() == "aur") { sk::detach({"konsole", "--hold", "-e", "/usr/lib/delayos/delay-aur", c["pkg"].s()}); return; }
        jobs[c["pkg"].s()] = {0, tr("대기 중")};
        update_cand(c["pkg"].s());
        inst->install(c["pkg"].s(), c["source"].s(), c["pkg"].s());
    }
    void launch(const Json &c) {
        auto r = std::make_shared<Json>();
        std::string id = c["id"].s(), src = c["source"].s(), pkg = c["pkg"].s();
        sk::work::run([r, id, src, pkg] { *r = ds::store::back::launch_argv(id, src, pkg); }, [r] {
            if (r->is_arr() && r->size()) {
                std::vector<std::string> a;
                for (size_t i = 0; i < r->size(); i++) a.push_back((*r)[i].s());
                sk::detach(a);
                app::quit(0);
            }
        });
    }
    std::string cand_sub(const Json &c) const {
        auto it = jobs.find(c["pkg"].s());
        if (it != jobs.end())
            return it->second.frac > 0 ? arg(tr("설치 중 %1%"), std::to_string(int(std::lround(it->second.frac * 100)))) : it->second.text;
        if (installed(c)) return tr("설치됨 · ") + (c["nogui"].b() ? tr("터미널에서 쓰는 프로그램입니다") : source_label(c));
        return source_label(c);
    }
    void update_cand(const std::string &pkg) {
        auto it = cands.find(pkg);
        if (it == cands.end()) return;
        auto jt = jobs.find(pkg);
        for (auto &w : it->second) {
            w.sub->set_text(cand_sub(w.c));
            w.bar->set_visible(jt != jobs.end());
            if (jt != jobs.end()) { w.bar->indeterminate = jt->second.frac <= 0; w.bar->set_value(float(std::max(0.0, jt->second.frac))); }
            w.btn->set_visible(jt == jobs.end() && !(installed(w.c) && w.c["nogui"].b()));
        }
    }
    void add_cand(Box *parent, const Json &c, bool primary) {
        auto *p = parent->add<Panel>(Box::Row, 0, theme::T::rMd, true);
        p->fixed_h = 60;
        p->pad[1] = 12; p->pad[3] = 12;
        p->adopt(new AppIcon(c["icon"].s(), "application-x-executable", 36));
        p->add<Spacer>(12, 0);
        auto *col = p->add<Box>(Box::Column, 0);
        col->stretch = 1;
        col->valign = Align::Center;
        col->add<Label>(c["name"].s(), 13, Weight::SemiBold);
        auto *sub = col->add<Label>(cand_sub(c), 12);
        sub->tone = Tone::Secondary;
        auto *bar = col->add<ProgressBar>();
        bar->fixed_h = 2;
        bar->set_visible(false);
        p->add<Spacer>(12, 0);
        bool ins = installed(c);
        Json cc = c;
        auto *btn = p->add<Button>(ins ? tr("열기") : c["source"].s() == "aur" ? tr("터미널에서 설치") : primary ? arg(tr("Linux용 %1 설치"), c["name"].s()) : tr("설치"),
                                   [this, cc] { if (installed(cc)) launch(cc); else install(cc); });
        btn->variant = primary || ins ? Button::Accent : Button::Ghost;
        btn->glyph = ins ? "window" : "download";
        btn->fixed_h = 32;
        btn->valign = Align::Center;
        cands[c["pkg"].s()].push_back({sub, bar, btn, c});
        update_cand(c["pkg"].s());
    }
    Button *action(Box *parent, const std::string &text, const std::string &glyph, bool accent, std::function<void()> fn) {
        auto *row = parent->add<Box>(Box::Row, 0);   // the button keeps its own width (QML: left aligned)
        auto *b = row->add<Button>(text, std::move(fn));
        b->glyph = glyph;
        b->variant = accent ? Button::Accent : Button::Ghost;
        b->fixed_h = 32;
        return b;
    }
    Label *text(Box *parent, const std::string &t, float size, Tone tone, bool wrap) {
        auto *l = parent->add<Label>(t, size);
        l->tone = tone;
        l->wrap = wrap;
        return l;
    }

    void rebuild() {
        body->clear();
        cands.clear();
        const Json &darling = info["darling"];
        std::string kind = info["kind"].s(), app_name = info["appName"].s();
        bool have_info = info.is_obj();
        // ---- what the file is
        auto *hd = body->add<Box>(Box::Row, 14);
        hd->adopt(new AppIcon(have_info ? info["icon"].s() : "", "delayos-macapps", 56));
        auto *hc = hd->add<Box>(Box::Column, 2);
        hc->stretch = 1;
        hc->valign = Align::Center;
        hc->add<Label>(have_info ? app_name : tr("파일 확인 중…"), 18, Weight::SemiBold);
        if (have_info) {
            std::vector<std::string> parts{kind == "macho" ? tr("Mac 명령줄 프로그램") : kind == "pkg" ? tr("Mac 설치 꾸러미") : tr("Mac 앱")};
            if (!info["version"].s().empty()) parts.push_back(tr("버전 ") + info["version"].s());
            if (!info["bundleId"].s().empty()) parts.push_back(info["bundleId"].s());
            text(hc, sk::join(parts, " · "), 12, Tone::Secondary, false);
        }
        text(hc, have_info ? info["file"].s() : file_arg, 12, Tone::Muted, false);
        if (verdict == "loading" || verdict == "searching") {
            auto *bar = body->add<ProgressBar>();
            bar->fixed_h = 3;
            bar->indeterminate = true;
        }
        if (verdict == "loading") text(body, tr("파일 안을 읽기 전용으로 살펴보고 있습니다. 큰 파일은 조금 걸릴 수 있습니다."), 13, Tone::Secondary, true);
        if (verdict == "searching") text(body, tr("딜레이스토어에서 Linux 버전을 찾는 중…"), 13, Tone::Secondary, false);

        // ---- verdict
        if (verdict != "loading" && verdict != "searching") {
            auto *card = body->add<Panel>(Box::Column, 10, 10, false);
            card->pad[0] = card->pad[2] = 14;
            card->pad[1] = card->pad[3] = 16;
            auto in = [&](std::initializer_list<const char *> l) { for (auto *x : l) if (verdict == x) return true; return false; };
            bool good = in({"linux", "builtin", "link"});
            Color col = good ? th().success() : in({"alt", "win", "web", "cli"}) ? Color::rgb(0xE8A23A) : th().danger();
            auto *vr = card->add<Box>(Box::Row, 8);
            vr->adopt(new Dot(col, good ? "check" : verdict == "cli" ? "terminal" : in({"alt", "win", "web"}) ? "swap" : "cross"));
            const Json &lin = entry["linux"];
            std::string head;
            if (verdict == "linux") head = lin.size() && installed(lin[size_t(0)]) ? tr("Linux 버전이 이미 설치되어 있습니다") : tr("Linux 버전이 있습니다");
            else if (verdict == "builtin") head = tr("DelayOS에 이미 들어 있는 기능입니다");
            else if (verdict == "link") head = tr("제작사가 Linux 버전을 제공합니다");
            else if (verdict == "alt") head = tr("Linux 버전은 없지만 대신 쓸 앱이 있습니다");
            else if (verdict == "win") head = tr("Windows 버전으로 실행할 수 있습니다");
            else if (verdict == "web") head = tr("웹 버전을 쓸 수 있습니다");
            else if (verdict == "cli") head = tr("명령줄 Mac 프로그램입니다");
            else if (verdict == "none")
                head = !info["error"].s().empty() ? info["error"].s() : kind == "unknown" && have_info ? tr("Mac 앱 파일이 아닌 것 같습니다") : tr("이 Mac 앱은 DelayOS에서 실행할 수 없습니다");
            auto *hl = vr->add<Label>(head, 15, Weight::SemiBold);
            hl->valign = Align::Center;
            std::string note = entry["note"].s();
            if (note.empty()) {
                if (verdict == "linux") note = entry["guessed"].b() ? tr("딜레이스토어에서 같은 이름의 앱을 찾았습니다. Mac용 파일 대신 Linux 버전을 설치하세요. 다른 앱일 수 있으니 이름과 제작자를 확인하세요.")
                                                                  : tr("Mac용 설치 파일은 DelayOS에서 실행되지 않습니다. 같은 앱의 Linux 버전을 설치하면 됩니다.");
                else if (verdict == "builtin") note = tr("따로 설치할 필요가 없습니다.");
                else if (verdict == "link") note = tr("Mac용 파일 대신 제작사 페이지에서 Linux용을 내려받으세요.");
                else if (verdict == "alt") note = tr("Mac용 파일은 실행되지 않습니다.");
                else if (verdict == "win") note = tr("Mac용 파일은 실행되지 않습니다. Linux용은 없지만 Windows용이 있습니다.");
                else if (verdict == "web") note = tr("Mac용 파일은 실행되지 않습니다. 브라우저에서 같은 서비스를 쓸 수 있습니다.");
                else if (verdict == "cli") note = tr("화면이 없는 Mac 명령줄 프로그램 일부는 Darling으로 실행할 수 있습니다. Darling은 실험 단계라서 실행되지 않는 프로그램이 많고, 화면이 있는 Mac 앱은 실행되지 않습니다.");
                else if (verdict == "none") note = tr("macOS 앱은 Mac에서만 동작하고, Linux용·Windows용·웹 버전을 찾지 못했습니다. 제작사 사이트에 Linux용이 있는지 확인하거나 딜레이스토어에서 비슷한 앱을 찾아보세요.");
            }
            if (!note.empty()) text(card, note, 13, Tone::Secondary, true);
            // Linux version(s)
            if (verdict == "linux") for (size_t i = 0; i < lin.size(); i++) add_cand(card, lin[i], i == 0);
            // built-in feature
            const Json &bi = entry["builtin"];
            if (verdict == "builtin" && bi.is_obj() && !bi["label"].s().empty()) {
                std::vector<std::string> argv;
                for (size_t i = 0; i < bi["argv"].size(); i++) argv.push_back(bi["argv"][i].s());
                action(card, bi["label"].s(), "", true, [argv] { sk::detach(argv); app::quit(0); });
            }
            // vendor's own Linux build
            std::string link = entry["link"].s();
            if (!link.empty() && (verdict == "link" || verdict == "linux"))
                action(card, tr("공식 다운로드 페이지 열기"), "web", verdict == "link", [link] { sk::detach({"xdg-open", link}); });
            // replacements
            const Json &alt = entry["alt"];
            if (alt.size() && verdict != "alt") {
                auto *l = text(card, tr("대신 쓸 수 있는 앱"), 12, Tone::Secondary, false);
                (void)l;
            }
            for (size_t i = 0; i < alt.size(); i++) add_cand(card, alt[i], false);
            // Windows version through the Delay Engine
            std::string winurl = entry["win"].s();
            if (!winurl.empty()) {
                auto *wc = card->add<Box>(Box::Column, 8);
                text(wc, tr("공식 페이지에서 Windows용 설치 파일(.exe)을 내려받아 두 번 클릭하면 DelayOS의 딜레이엔진에서 실행됩니다. 모든 Windows 프로그램이 동작하는 것은 아닙니다."), 12, Tone::Secondary, true);
                action(wc, tr("Windows 버전 내려받기"), "download", verdict == "win", [winurl] { sk::detach({"xdg-open", winurl}); });
            }
            // web version
            std::string web = entry["web"].s();
            if (!web.empty()) action(card, tr("웹 버전 열기"), "web", verdict == "web", [web] { sk::detach({"xdg-open", web}); });
            // unknown app: look-alikes from the Store
            if (verdict == "none") {
                if (similar.size()) text(card, tr("딜레이스토어에서 찾은 이름이 비슷한 앱 (같은 앱이 아닐 수 있습니다)"), 12, Tone::Secondary, false);
                for (size_t i = 0; i < similar.size(); i++) add_cand(card, similar[i], false);
                std::string nm = app_name;
                action(card, arg(tr("딜레이스토어에서 “%1” 검색"), nm), "search", false, [nm] { sk::detach({"delay-store", "--search", nm}); app::quit(0); });
            }
            // Darling: command-line programs only, on demand
            bool dar = verdict == "cli" || (verdict == "none" && have_info && kind == "pkg");
            if (dar) {
                if (!darling["installed"].b()) {
                    action(card, tr("Darling 설치 (실험적)"), "terminal", verdict == "cli", [] { sk::detach(ds::mac::darling_install_argv()); });
                } else {
                    std::string p = info["path"].s();
                    action(card, tr("Darling으로 실행 (실험적)"), "terminal", true, [p, kind] { sk::detach(ds::mac::darling_argv(p, kind)); app::quit(0); });
                }
                if (!darling["installed"].b()) {
                    std::string pkg = darling["pkg"].s().empty() ? "darling-bin" : darling["pkg"].s();
                    text(card, verdict == "cli" ? arg(tr("터미널이 열리고 AUR의 %1 꾸러미를 설치합니다. 내려받는 양이 크고 DelayOS가 검증한 꾸러미가 아닙니다."), pkg)
                                                : tr("이 설치 파일이 명령줄 도구라면 Darling으로 시도해 볼 수 있습니다. 화면이 있는 앱은 Darling으로도 실행되지 않습니다."),
                         12, Tone::Muted, true);
                }
            }
        }
        if (have_info && kind == "dmg" && !info["readOk"].b() && verdict != "loading")
            text(body, !info["have7z"].b() ? tr("7-Zip이 없어서 디스크 이미지 안을 읽지 못했습니다. 파일 이름으로만 판단했습니다.")
                                          : tr("디스크 이미지 안을 읽지 못했습니다(암호화되었거나 지원하지 않는 형식). 파일 이름으로만 판단했습니다."), 12, Tone::Muted, true);

        // ---- why / footer
        if (why) {
            auto *wc = body->add<Panel>(Box::Column, 0, theme::T::rMd, false);
            wc->pad[0] = wc->pad[2] = 12;
            wc->pad[1] = wc->pad[3] = 14;
            text(wc, tr("macOS 앱은 Apple의 시스템 구성 요소(Cocoa, Metal 등)에 맞춰 만들어져 Linux에서 그대로 실행되지 않습니다. Windows 프로그램의 Wine처럼 완성도 높은 호환 계층이 Mac 앱에는 없습니다. Darling은 일부 명령줄 프로그램만 실행합니다.\n\nmacOS를 가상 머신으로 돌리는 방법은 Apple 사용권 계약상 Apple 하드웨어에서만 허용되므로 DelayOS는 제공하지 않습니다. 그래서 같은 앱의 Linux 버전, Windows 버전, 웹 버전 순서로 안내합니다."),
                 12, Tone::Secondary, true);
        }
        auto *ft = body->add<Box>(Box::Row, 16);
        ft->fixed_h = 32;
        auto *l1 = new Link(why ? tr("설명 접기") : tr("왜 그대로 실행할 수 없나요?"), [this] { why = !why; Loop::get().after(0, [this] { rebuild(); }); });
        l1->valign = Align::Center;
        ft->adopt(l1);
        auto *l2 = new Link(tr("Mac에서 쓰던 앱 찾기"), [] { sk::detach({"delay-store", "--mac"}); app::quit(0); });
        l2->valign = Align::Center;
        ft->adopt(l2);
        ft->add<Spacer>(0, 1);
        auto *close = ft->add<Button>(tr("닫기"), [] { app::quit(0); });
        close->fixed_w = 80;
        close->fixed_h = 32;
        close->valign = Align::Center;
        fit();
    }

    // QML: height = clamp(150, available - 80, body + 40), width 560, fixed
    void fit() {
        int avail = 900;
        for (auto *o : Wl::get().outputs)
            if (o->lh > 0) { avail = o->lh - 48; break; }
        int h = int(std::ceil(preferred(body, 560).h));   // the body carries the 20 px margins as padding
        h = std::max(150, std::min(avail - 80, h));
        if (h != cur_h_) {
            // every call commits: min may never pass max (xdg_toplevel invalid_size kills the connection)
            if (h > cur_h_) { g_win->set_max_size(560, h); g_win->set_min_size(560, h); }
            else { g_win->set_min_size(560, h); g_win->set_max_size(560, h); }
            bool grew = cur_h_ > 0 && h > cur_h_;
            g_win->set_size(560, h);
            cur_h_ = h;
            if (grew) keep_on_screen();
        }
    }
    // the window grows downward from where KWin placed it (a Wayland client cannot move itself): once the new size is
    // on screen, a one-off KWin script moves it back inside the work area, so the 닫기 row is not under the dock (G8)
    void keep_on_screen() {
        Loop::get().after(250, [] {
            std::string pid = std::to_string(getpid());
            std::string js =
                "for (const w of workspace.windowList()) {\n"
                "    if (w.pid !== " + pid + " || !w.normalWindow) continue;\n"
                "    const a = workspace.clientArea(KWin.PlacementArea, w), g = w.frameGeometry;\n"
                "    if (g.y + g.height <= a.y + a.height) continue;\n"
                "    w.frameGeometry = { x: g.x, y: Math.max(a.y, a.y + (a.height - g.height) / 2), width: g.width, height: g.height };\n"
                "}\n";
            bus::kwin_script("delay-macapps-" + pid, js);
            Loop::get().after(1500, [pid] { bus::kwin_script_unload("delay-macapps-" + pid); });
        });
    }
    int cur_h_ = 0;
};
} // namespace

int main(int argc, char **argv) {
    std::vector<std::string> args;
    for (int i = 1; i < argc; i++) if (argv[i][0]) args.push_back(argv[i]);
    std::vector<std::string> files;
    for (auto &a : args) if (!sk::starts(a, "--")) files.push_back(a);
    if (files.empty()) { execl("/usr/bin/delay-store", "delay-store", "--mac", (char *)nullptr); return 1; }
    std::string path = files[0];
    if (sk::starts(path, "file://")) {   // urllib unquote
        std::string u = path.substr(7), o;
        for (size_t i = 0; i < u.size(); i++) {
            if (u[i] == '%' && i + 2 < u.size() && isxdigit(u[i + 1]) && isxdigit(u[i + 2])) { o += char(std::stoi(u.substr(i + 1, 2), nullptr, 16)); i += 2; }
            else o += u[i];
        }
        path = o;
    }
    if (std::find(args.begin(), args.end(), "--json") != args.end()) {
        std::string s = ds::mac::analyze(path).dump();
        fwrite(s.data(), 1, s.size(), stdout);
        fputc('\n', stdout);
        return 0;
    }
    if (!app::init(argc, argv, nullptr)) return 1;
    auto *win = new Window(tr("Mac 앱"), kAppId, 560, 300);
    g_win = win;
    static Dlg d;
    d.file_arg = path;
    auto *body = new Box(Box::Column, 14);
    body->padding(20);
    d.body = body;
    win->set_root(body);
    d.start();
    win->show();
    int rc = app::run();
    d.inst.reset();
    return rc;
}
