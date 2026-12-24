// 하는 일: 로블록스 런처 DelayStrap 의 C++ 판 delay-strap-native 예요. 파이썬 판(/usr/bin/delay-strap + qml/*.qml)과
//          같은 창·페이지·동작이에요: 처음 화면(Wizard), 홈(플레이·최근 플레이·내 게임), 13개 설정 페이지, 검색,
//          Sober 설치(스토어 설치기 libflatpak)·업데이트·복구·제거, 처음 설정 안내(onboard.py --agreed, EV 줄).
//   delay-strap                 창 (처음이면 환영 화면)
//   delay-strap --settings      설정 페이지로
//   delay-strap --install [URI] Sober 가 없을 때: 설치한 뒤 Roblox 시작
//   delay-strap --setup [URI]   Roblox 를 아직 안 내려받았을 때(launch 가 보냄): 동의 창부터
// 부르는 곳: /usr/bin/delay-strap (있으면 이걸 exec; DELAY_APPS_PY=1 이면 파이썬 판). 뒷단은 back.cpp.
#include "../common/syskit.h"
#include "../common/uikit.h"
#include "back.h"
#include "installer.h"
#include "core/loop.h"
#include "gfx/image.h"
#include "ui/app.h"
#include "ui/controls.h"
#include "ui/edit.h"
#include "ui/portal.h"
#include "ui/theme.h"
#include "ui/window.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <ctime>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include <xkbcommon/xkbcommon-keysyms.h>

using namespace ds;
using namespace ds::ui;
using sk::Json;
using sk::tr;

namespace {
const char *APP_ID = "org.delayos.delaystrap";
const char *VERSION = "1.1";
const char *HERE = "/usr/share/delayos/apps/delaystrap";

// ---------------------------------------------------------------- small widgets
// a text field that reports "editing finished" (Enter or leaving it), as QML's onEditingFinished
struct Field : TextField {
    explicit Field(std::string ph = {}) : TextField(std::move(ph)) { radius = theme::T::rSm; }
    std::function<void()> finished;
    bool armed = false;
    bool on_key(const KeyEvent &e) override {
        if (finished && e.pressed && (e.sym == XKB_KEY_Return || e.sym == XKB_KEY_KP_Enter)) { armed = false; finished(); return true; }
        armed = true;
        return TextField::on_key(e);
    }
    void on_focus(bool on) override {
        TextField::on_focus(on);
        if (!on && armed && finished) { armed = false; auto f = finished; Loop::get().defer([f] { f(); }); }
    }
};

// rounded tile with a glyph (STile)
struct Tile : Widget {
    std::string glyph;
    float size;
    Tile(std::string g, float s) : glyph(std::move(g)), size(s) { fixed_w = fixed_h = s; valign = Align::Center; halign = Align::Start; }
    void paint(Canvas &c, const Rect &) override {
        auto &t = theme::get();
        c.round(rect, size * .28f, t.accent.with_alpha(t.dark ? .20f : .14f));
        float g = std::round(size * .5f);
        draw_glyph(c, glyph, rect.x + size / 2, rect.y + size / 2, g, t.accent, 1.6f);
    }
};

// the launcher's own icon (SAppIcon)
Icon *app_icon(Box *b, float size, const std::string &name = "delayos-delaystrap") {
    auto *ic = b->add<Icon>(name, size);
    ic->full_colour = true;
    ic->valign = Align::Center;
    return ic;
}
Label *txt(Box *b, const std::string &s, float size = 13, Weight w = Weight::Normal, Tone tone = Tone::Primary, bool wrap = true) {
    auto *l = b->add<Label>(s, size, w);
    l->tone = tone;
    l->wrap = wrap;
    return l;
}
Label *sub(Box *b, const std::string &s) { return txt(b, s, 12, Weight::Normal, Tone::Secondary); }
Button *button(Box *b, const std::string &s, std::function<void()> fn, Button::Variant v = Button::Default) {
    auto *x = b->add<Button>(s, std::move(fn));
    x->variant = v;
    x->valign = Align::Center;
    return x;
}
Toggle *toggle(bool on, std::function<void(bool)> fn) { auto *t = new Toggle(on, std::move(fn)); t->valign = Align::Center; return t; }
Dropdown *dropdown(std::vector<std::string> items, int cur, std::function<void(int)> fn, float w = 150) {
    auto *d = new Dropdown(std::move(items), std::max(0, cur), std::move(fn));
    d->fixed_w = w;
    d->valign = Align::Center;
    return d;
}
SettingsRow *srow(Box *b, const std::string &title, const std::string &subtitle, const std::string &glyph, Widget *ctl = nullptr) {
    auto *r = b->add<SettingsRow>(title, subtitle, glyph);
    r->set_subtitle_lines(2);     // SRow: a long description wraps once instead of being cut at the default size
    if (ctl) r->set_control(ctl);
    return r;
}
void header(Box *b, const std::string &s) { b->add<SectionHeader>(s); }
// a coloured note box (the red / yellow boxes of the pages)
void note(Box *b, const std::string &s, Color c) {
    auto *box = b->add<Box>(Box::Column);
    box->padding(12, 14);
    box->bg = c.with_alpha(.12f);
    box->radius = theme::T::rSm;
    txt(box, s, 13);
}
Box *hrow(Box *b, float spacing = 8) { return b->add<Box>(Box::Row, spacing); }

std::string mb(double n) {
    char buf[32];
    if (n >= 1073741824.0) snprintf(buf, sizeof buf, "%.1f GB", n / 1073741824.0);
    else snprintf(buf, sizeof buf, "%d MB", (int)std::lround(n / 1048576.0));
    return buf;
}
std::string pfx(const std::string &tmpl, const std::string &a) {   // "%1" in a translated text
    return sk::replace_all(tmpl, "%1", a);
}
void open_url(const std::string &u) { sk::detach({"xdg-open", u}); }
std::string dir_of(const std::string &p) { auto i = p.rfind('/'); return i == std::string::npos ? p : p.substr(0, i); }

// ---------------------------------------------------------------- the background (Backdrop.qml)
struct Backdrop : Stack {
    struct Flake { float x0, r0, ph, sw; };
    std::vector<Flake> flakes;
    pixman_image_t *img = nullptr, *glow = nullptr;
    std::string glow_key;
    std::string img_key;
    float px = -1, py = -1, gx = -1, gy = -1;   // pointer, glow centre
    int timer = -1;
    std::function<bool()> want_bg, want_snow, want_glow;
    std::function<std::string()> bg_path;
    std::function<float()> bg_opacity, bg_dim;
    ~Backdrop() override { if (img) pixman_image_unref(img); if (glow) pixman_image_unref(glow); }
    Widget *hit(float x, float y) override {
        if (want_glow && want_glow()) { px = x; py = y; tick(); }
        return Stack::hit(x, y);
    }
    void tick() {
        if (timer >= 0) return;
        bool snow = want_snow && want_snow(), glow = want_glow && want_glow();
        auto *w = window();
        if (!w || (!snow && !glow) || !w->active()) return;
        timer = Loop::get().after(33, [this] {
            timer = -1;
            if (gx < 0) { gx = px; gy = py; }
            gx += (px - gx) * .22f;
            gy += (py - gy) * .22f;
            update();
            bool snow2 = want_snow && want_snow();
            bool moving = std::fabs(px - gx) > .5f || std::fabs(py - gy) > .5f;
            if (snow2 || moving) tick();
        });
    }
    void paint(Canvas &c, const Rect &dirty) override {
        auto &t = theme::get();
        c.fill(rect, t.windowBg());
        if (want_bg && want_bg()) {
            std::string p = bg_path();
            std::string key = p + "|" + std::to_string((int)rect.w) + "x" + std::to_string((int)rect.h) + "@" + std::to_string(scale());
            if (key != img_key) {
                if (img) pixman_image_unref(img);
                img = ds::icon::load_file(p.c_str(), int(rect.w * scale()), int(rect.h * scale()));
                img_key = key;
            }
            if (img) c.image_scaled(img, rect, bg_opacity());
            float dim = bg_dim();
            if (dim > 0) c.fill(rect, Color::black(dim));
        }
        if (want_glow && want_glow() && px >= 0) {
            float cx = gx < 0 ? px : gx, cy = gy < 0 ? py : gy;
            float op = t.dark ? .30f : .16f;
            float sc = scale();
            int d = int(560 * sc);
            std::string gk = std::to_string(t.accent.r) + "," + std::to_string(t.accent.g) + "," + std::to_string(t.accent.b) + "@" + std::to_string(d) + (t.dark ? "d" : "l");
            if (gk != glow_key) {     // a smooth radial gradient (accent in the middle, clear at 280 px), made once per colour/scale
                if (glow) pixman_image_unref(glow);
                glow = pixman_image_create_bits(PIXMAN_a8r8g8b8, d, d, nullptr, 0);
                pixman_point_fixed_t c0 = {pixman_double_to_fixed(d / 2.0), pixman_double_to_fixed(d / 2.0)};
                auto pm = [&](float a) {
                    pixman_color_t col = {uint16_t(t.accent.r * 257), uint16_t(t.accent.g * 257), uint16_t(t.accent.b * 257), uint16_t(65535 * a)};   // stops are not premultiplied
                    return col;
                };
                pixman_gradient_stop_t stops[2] = {{pixman_double_to_fixed(0), pm(op)}, {pixman_double_to_fixed(1), pm(0)}};
                pixman_image_t *g = pixman_image_create_radial_gradient(&c0, &c0, 0, pixman_double_to_fixed(d / 2.0), stops, 2);
                pixman_image_composite32(PIXMAN_OP_SRC, g, nullptr, glow, 0, 0, 0, 0, 0, 0, d, d);
                pixman_image_unref(g);
                glow_key = gk;
            }
            c.image(glow, cx - 280, cy - 280);
        }
        if (want_snow && want_snow()) {
            if (flakes.empty())
                for (int i = 0; i < 40; i++)
                    flakes.push_back({float(rand()) / RAND_MAX, float(rand()) / RAND_MAX, float(rand()) / RAND_MAX, float(rand()) / RAND_MAX});
            double now = double(clock_gettime_ms()) / 1000.0;
            for (auto &f : flakes) {
                float d = 9.f + f.r0 * 9.f;                       // seconds per fall
                float ph = float(std::fmod(now / d + f.ph, 1.0));
                float y = -10 + ph * (rect.h + 20);
                float swp = 2.6f + f.sw * 1.5f;
                float sway = 9.f * (1 - std::cos(float(now) / swp * 3.14159f));
                float s = 2 + f.r0 * 3;
                Color col = t.dark ? Color::white(1) : t.accent;
                c.round({rect.x + f.x0 * rect.w + sway, rect.y + y, s, s}, s / 2, col.with_alpha(.18f + f.r0 * .3f));
            }
        }
        Stack::paint(c, dirty);
    }
    static long long clock_gettime_ms() { timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000; }
};

// ---------------------------------------------------------------- the launcher state (main.qml)
// A row whose children all get the same width (the preset cards: by content they came out unequal)
class EqualRow : public Box {
public:
    explicit EqualRow(float gap) : Box(Box::Row, gap) {}
    Size measure(float avail_w) override {
        int n = int(children().size());
        float h = 0, cw = n ? (avail_w - spacing * (n - 1)) / n : 0;
        for (auto *c : children()) h = std::max(h, c->fixed_h > 0 ? c->fixed_h : c->measure(cw).h);
        return {avail_w, h};
    }
    void arrange() override {
        int n = int(children().size());
        if (!n) return;
        float cw = (rect.w - spacing * (n - 1)) / n, x = rect.x;
        for (auto *c : children()) { c->place({std::round(x), rect.y, std::round(x + cw) - std::round(x), rect.h}); x += cw + spacing; }
    }
};

struct NavE { const char *id, *t, *glyph; };
struct NavG { const char *g; std::vector<NavE> items; };
const std::vector<NavG> NAV = {
    {"기본", {{"home", "홈", "gamepad"}, {"integr", "연동 기능", "web"}, {"deploy", "배포", "power"}, {"look", "외관", "contrast"}}},
    {"구성", {{"roblox", "Roblox 설정 · FPS", "sun"}, {"flagset", "FastFlag 설정", "sun"}, {"flags", "FastFlag 편집기", "terminal"},
              {"ext", "확장 기능", "package"}, {"manager", "관리자", "hdd"}, {"sober", "설정", "monitor"}}},
    {"더 보기", {{"shortcuts", "바로 가기", "swap"}, {"news", "뉴스", "bag"}, {"about", "정보", "shield"}}}};
const std::vector<std::pair<const char *, const char *>> INDEX = {
    {"플레이 실행 게임 시작 Sober 상태", "home"}, {"MangoHud 오버레이 FPS 표시", "sober"}, {"XWayland로 실행 X11", "sober"},
    {"최근 플레이 최근에 한 게임 플레이 시간 기록 지우기", "home"}, {"최근 플레이 기록 게임 이름 가져오기 roblox.com", "integr"},
    {"게임 참가 나가기 알림", "integr"}, {"Discord 디스코드 상태 표시 참가", "integr"}, {"서버 위치", "integr"},
    {"사용자 정의 연동 프로그램 함께 실행", "integr"}, {"수직 동기화 vsync 지연", "deploy"}, {"gamescope 전체 화면", "deploy"},
    {"CPU 코어 제한 affinity", "deploy"}, {"메모리 제한", "deploy"}, {"다른 Roblox 종료", "deploy"}, {"캐시 정리 로그 정리", "deploy"},
    {"NVIDIA 대기 프레임 스레드 최적화", "deploy"}, {"눈 효과 그러데이션 배경 이미지 GIF", "look"}, {"테마 강조 색 확대 축소 스크롤", "look"},
    {"MSAA 안티앨리어싱 텍스처 품질 하늘 회색 풀 거리 LOD 복셀 조명", "flagset"}, {"FastFlag 플래그 추가 삭제 편집기", "flags"},
    {"Rojo Vinegar 확장", "ext"}, {"Sober 설치 업데이트 복구 제거 버전 저장 공간", "manager"},
    {"프리셋 저지연 렌더러 Vulkan OpenGL 그래픽 최적화 GameMode HiDPI", "sober"}, {"게임패드 콘솔 모바일 터치 libsecret 로그인", "sober"},
    {"설정 파일 백업 초기화 내보내기 가져오기 프로필 알림", "sober"}, {"바탕화면 시작 메뉴 바로 가기 Place ID 비공개 서버", "shortcuts"},
    {"FPS 제한 해제 프레임 속도 FramerateCap GlobalBasicSettings Roblox 설정 파일 마우스 감도 소리", "roblox"},
    {"모드 커서 사망 효과음 없어진 기능 Roblox 규칙", "about"}, {"뉴스 업데이트 소식", "news"}, {"정보 라이선스 약관", "about"}};

struct App {
    Window *win = nullptr;
    Backdrop *bd = nullptr;
    Box *wizard_box = nullptr, *main_box = nullptr, *sidebar = nullptr;
    Scroll *scroll = nullptr;
    Label *top_title = nullptr;
    IconButton *b_back = nullptr, *b_fwd = nullptr;
    Field *search = nullptr;
    std::unique_ptr<ds::store::Installer> installer;

    Json st = Json::obj(), ui = Json::obj();
    std::string tier = "high";
    bool wizard = false, more_open = false;
    std::string page = "home", query;
    std::vector<std::string> back, fwd;
    std::string pending_uri;
    bool play_after_install = false, auth_cancelled = false;
    std::string job;               // install | update | repair | remove | ""
    double frac = -1;
    std::string line;
    std::string update_state;      // "" | checking | none | available
    bool setup_active = false, setup_stopped = false, setup_wanted = false;
    std::string setup_stage, setup_text;
    double setup_percent = -1;
    bool consent_open = false;
    int rebuild_pending = 0;
    std::string built_page;

    // page-local state (QML page properties); cleared when another page opens
    Json recent = Json::arr(), games = Json::arr(), disk, links, hw, diag, gbs, sc, news;
    std::vector<std::string> cmds;
    bool hw_known = false, fixing = false, mh_busy = false, cmds_loaded = false;
    int flag_pick = 0;
    std::string flag_q, gbs_q, add_val;
    bool add_bool = true;
    std::set<std::string> expanded;
    int gkind = 0;
    std::string gname, gplace, gcode, ginst;

    bool low_end() const { return tier == "low" || tier == "potato"; }
    const Json &opts() const { return st["opts"]; }
    std::string opt(const char *k) const { return opts()[k].str(); }
    bool installed() const { return st["installed"].b(); }

    // ---- data
    void load() { st = dsb::status(); rebuild(); }
    void set_ui(const std::string &k, const Json &v) { ui.set(k, v); dsb::ui_set(k, v); if (k == "zoom") apply_zoom(); rebuild(); }
    void apply_zoom() { if (win) win->set_zoom(std::clamp((float)ui["zoom"].d(100) / 100.f, .5f, 3.f)); }
    void rebuild() {
        if (rebuild_pending++) return;
        Loop::get().defer([this] { rebuild_pending = 0; build(); });
    }
    void toast(const std::string &s, const std::string &g) { if (win) win->toast(s, g); }
    void toast_r(const Json &r, const std::string &ok, const std::string &fail) {
        bool o = r["ok"].b();
        toast(o ? ok : (r["error"].is_str() && !r["error"].s().empty() ? r["error"].s() : fail), o ? "check" : "cross");
    }
    void notify(const std::string &s) {
        if (opt("notify") != "0" && !win->active()) sk::detach({"notify-send", "-a", "DelayStrap", "-i", "delayos-delaystrap", "DelayStrap", s});
    }
    void apply_theme() {
        std::string m = ui["theme"].str("system");
        theme::reload();
        if (m == "dark" || m == "light") const_cast<theme::T &>(theme::get()).dark = (m == "dark");
        theme::changed.emit();
    }

    // ---- navigation
    void go(const std::string &p) {
        if (!query.empty()) { query.clear(); search->set_text(""); if (p == page) { rebuild(); return; } }
        if (p == page) return;
        back.push_back(page);
        if (back.size() > 30) back.erase(back.begin());
        fwd.clear();
        open_page(p);
    }
    void go_back() { if (back.empty()) return; fwd.push_back(page); std::string p = back.back(); back.pop_back(); open_page(p); }
    void go_fwd() { if (fwd.empty()) return; back.push_back(page); std::string p = fwd.back(); fwd.pop_back(); open_page(p); }
    void open_page(const std::string &p) {
        leave_page();
        page = p;
        recent = Json::arr(); games = Json::arr(); disk = Json(); links = Json(); diag = Json(); gbs = Json(); sc = Json(); news = Json();
        hw_known = false; cmds_loaded = false; flag_q.clear(); gbs_q.clear();
        enter_page();
        rebuild();
    }
    std::string title_of(const std::string &id) {
        for (auto &g : NAV) for (auto &e : g.items) if (id == e.id) return tr(e.t);
        return id;
    }

    // ---- launch flow (main.qml)
    void to(const std::string &p) { if (built_page.empty()) page = p; else if (page != p || !query.empty()) { query.clear(); if (search) search->set_text(""); open_page(p); } }   // before the first build only the start page is set
    void handle_args(const std::vector<std::string> &args) {
        for (auto &a : args) {
            if (sk::starts(a, "roblox:") || sk::starts(a, "roblox-player:")) pending_uri = a;
            if (a == "--install") { play_after_install = true; wizard = false; to("home"); if (!installed()) Loop::get().defer([this] { ask_install(); }); }
            if (a == "--settings") { wizard = false; to("sober"); }
            if (a == "--setup") { wizard = false; to("home"); setup_wanted = true; }
        }
    }
    void play(const std::string &uri) {
        if (!installed()) { play_after_install = true; pending_uri = uri; wizard = false; if (page != "home") open_page("home"); ask_install(); return; }
        if (setup_active) return;
        if (dsb::onboard_need()) { pending_uri = uri; wizard = false; if (page != "home") open_page("home"); ask_consent(); }
        else launch(uri);
    }
    void launch(const std::string &uri) {
        std::vector<std::string> a = {std::string(HERE) + "/launch", "--play"};
        if (!uri.empty()) a.push_back(uri);
        sk::detach(a);
        if (!uri.empty() && uri == pending_uri) pending_uri.clear();
        toast(tr("Roblox를 시작합니다"), "check");
        if (opt("close") != "0") Loop::get().after(900, [] { app::quit(0); });
        rebuild();
    }
    void setup_event(const std::string &stage, const std::string &txt, double pct) {
        if (stage.empty() || stage == "done") { setup_active = false; setup_stage.clear(); setup_text.clear(); setup_percent = -1; rebuild(); return; }
        setup_stage = stage; setup_text = txt; setup_percent = std::isnan(pct) ? -1 : std::min(100.0, pct);
        if (!setup_active) { wizard = false; if (page != "home") open_page("home"); }
        setup_active = true;
        rebuild();
    }
    void setup_cancel() {
        bool was_err = setup_stage == "error";
        setup_active = false; setup_stage.clear(); setup_text.clear(); setup_percent = -1;
        if (!was_err) { setup_stopped = true; dsb::onboard_cancel(); }
        rebuild();
    }
    void start_setup() {
        setup_stopped = false;
        setup_event("terms", "", -1);
        // the UI language goes along: LC_ALL=C (for the progress parsing elsewhere) must not make onboard.py English
        sk::work::spawn({"/usr/bin/python3", std::string(HERE) + "/onboard.py", "--agreed"},
            [this](std::string_view l) {
                auto e = sk::split(std::string(l), '\t');
                if (e.size() >= 2 && e[0] == "EV" && !setup_stopped)
                    setup_event(e[1], e.size() > 3 ? e[3] : "", e.size() > 2 && !e[2].empty() ? atof(e[2].c_str()) : NAN);
            },
            [this](int code) {
                bool stopped = setup_stopped;
                setup_stopped = false;
                if (code == 0) { setup_event("done", "", -1); load(); launch(pending_uri); }
                else if (stopped || code == 2) setup_event("done", "", -1);
                else if (setup_stage != "error") setup_event("error", tr("Sober 설정을 끝내지 못했습니다. 다시 시도하세요."), -1);
            },
            {"LC_ALL=C", "DELAYOS_LANG=" + sk::locale_code()});
    }
    void ask_consent() {
        if (consent_open) return;
        consent_open = true;
        auto *extra = column(10);
        txt(extra, tr("Sober는 처음 시작할 때 자기 이용 약관을 보여 주고 [계속](Continue) 버튼을 눌러야 Roblox 앱을 내려받습니다.\n\n여기서 동의하면 Sober 이용 약관에 동의하는 것이며, DelayStrap이 그 [계속] 버튼을 대신 눌러 드립니다. 내려받는 동안의 진행 상황은 이 창에 보입니다."));
        sub(extra, tr("직접 읽고 누르고 싶으면 [Sober에서 직접 설정]을 고르세요. Sober 창이 그대로 열립니다."));
        auto *l = button(extra, tr("Sober 이용 약관 보기"), [] { open_url("https://sober.vinegarhq.org/notice.txt"); }, Button::Subtle);
        l->halign = Align::Start;
        auto *d = Dialog::open(win, tr("Sober 설정을 DelayStrap이 마무리할까요?"), "",
            {tr("취소"), tr("Sober에서 직접 설정"), tr("동의하고 계속")}, [this](int i) {
                consent_open = false;
                if (i == 2) start_setup();
                else if (i == 1) {
                    std::vector<std::string> a = {"flatpak", "run", "org.vinegarhq.Sober"};
                    if (!pending_uri.empty()) a.push_back(pending_uri);
                    sk::detach(a);
                    pending_uri.clear();
                    rebuild();
                }
            }, 2, 0, extra);
        d->width = 500;
    }
    void ask_install() {
        if (!installed() && job.empty()) {
            auto *extra = column(10);
            txt(extra, tr("Flathub에서 Sober(org.vinegarhq.Sober, VinegarHQ 제작, 무료·소스 비공개)와 필요한 런타임을 내려받습니다(처음에는 약 1.7 GB). Sober 이용 약관이 적용되며, Sober는 처음 실행할 때 약관 동의를 묻고 Roblox Android 앱을 직접 내려받습니다."));
            auto *l = button(extra, tr("Sober 이용 약관 보기"), [] { open_url("https://sober.vinegarhq.org/notice.txt"); }, Button::Subtle);
            l->halign = Align::Start;
            auto *d = Dialog::open(win, tr("Sober 설치"), "", {tr("취소"), tr("설치")}, [this](int i) {
                if (i == 1) install_sober(); else play_after_install = false;
            }, 1, 0, extra);
            d->width = 460;
        }
    }
    std::string scope_arg() { return installed() && !st["system"].b() ? "--user" : "--system"; }
    static std::string install_why(const std::string &m) {
        for (unsigned char c : m) if (c >= 0xE0) return m;     // the installer already said it in Korean
        std::string l = sk::lower(m);
        for (auto *k : {"no space left", "not enough space", "not enough disk space", "insufficient space"})
            if (sk::contains(l, k)) return tr("저장 공간이 부족합니다. Sober에는 약 2GB가 필요합니다.");
        for (auto *k : {"could not resolve", "couldn't resolve", "could not connect", "couldn't connect", "connection refused",
                        "connection timed out", "connection reset", "timed out", "timeout", "network is unreachable",
                        "name or service not known", "temporary failure in name resolution", "no route to host",
                        "while fetching", "unable to load summary", "failed to connect"})
            if (sk::contains(l, k)) return tr("Flathub에 연결하지 못했습니다. 인터넷 연결을 확인한 뒤 다시 시도하세요.");
        return "";
    }
    void install_sober() { job = "install"; frac = 0; line = tr("준비 중…"); installer->install("sober", "flathub", "org.vinegarhq.Sober"); rebuild(); }
    void flatpak_job(const std::string &id, const std::string &text, std::vector<std::string> argv) {
        job = id; frac = -1; line = text;
        sk::work::spawn(argv, [this](std::string_view l0) {
            std::string l(l0);
            line = l;
            std::string low = sk::lower(l);
            if (sk::contains(low, "not authorized") || sk::contains(low, "dismissed") ||
                (sk::contains(low, "authentication") && (sk::contains(low, "cancel") || sk::contains(low, "fail"))))
                auth_cancelled = true;
            auto p = l.find('%');
            if (p != std::string::npos) {
                size_t s = p;
                while (s > 0 && isdigit((unsigned char)l[s - 1]) && p - s < 3) s--;
                if (s < p) frac = std::min(1.0, atoi(l.c_str() + s) / 100.0);
            }
            rebuild();
        }, [this, id](int code) {
            job.clear();
            if (id == "remove") update_state.clear();
            else if (code == 0) update_state = "none";
            if (code != 0 && auth_cancelled) { auth_cancelled = false; toast(tr("인증을 취소했어요"), "cross"); load(); return; }
            auth_cancelled = false;
            std::string msg = code != 0 ? tr("완료하지 못했습니다") : id == "update" ? tr("Sober가 최신 버전입니다")
                              : id == "repair" ? tr("Sober를 다시 설치했습니다") : tr("Sober를 제거했습니다");
            toast(msg, code == 0 ? "check" : "cross");
            notify(msg);
            load();
        });
        rebuild();
    }
    void update_sober() { flatpak_job("update", tr("업데이트를 확인하는 중…"), {"flatpak", "update", "-y", "--noninteractive", scope_arg(), "org.vinegarhq.Sober"}); }
    void repair_sober() { flatpak_job("repair", tr("Sober를 다시 설치하는 중…"), {"flatpak", "install", "-y", "--noninteractive", "--reinstall", scope_arg(), "flathub", "org.vinegarhq.Sober"}); }
    void remove_sober() { flatpak_job("remove", tr("제거하는 중…"), {"flatpak", "uninstall", "-y", "--noninteractive", scope_arg(), "org.vinegarhq.Sober"}); }
    void check_update() {
        update_state = "checking";
        auto found = std::make_shared<bool>(false);
        sk::work::spawn({"flatpak", "remote-ls", "--updates", scope_arg(), "--app", "--columns=application"},
            [found](std::string_view l) { if (l.find("org.vinegarhq.Sober") != std::string_view::npos) *found = true; },
            [this, found](int code) {
                if (*found) update_state = "available";
                else if (update_state == "checking") update_state = code == 0 ? "none" : "";
                rebuild();
            });
        rebuild();
    }
    void installer_progress(const std::string &key, double f, const std::string &t) { if (key == "sober") { frac = f; line = t; rebuild(); } }
    void installer_finished(const std::string &key, bool ok, const std::string &msg) {
        if (key != "sober") return;
        job.clear();
        load();
        notify(ok ? tr("Sober를 설치했습니다") : tr("Sober를 설치하지 못했습니다"));
        if (ok) {
            toast(tr("Sober를 설치했습니다"), "check");
            if (play_after_install) { play_after_install = false; play(pending_uri); }
        } else {
            play_after_install = false;
            std::string why = install_why(msg);
            toast(why.empty() ? tr("설치하지 못했습니다") : why, "cross");
            line = why.empty() ? msg : why;
        }
    }

    // ---- page enter / leave (Component.onCompleted / onDestruction)
    void enter_page();
    void leave_page() {
        if (win) if (auto *f = win->focused()) win->set_focus(nullptr), (void)f;   // a field being left saves (Field::on_focus)
    }

    // ---- build
    void build();
    void build_sidebar();
    void build_wizard();
    Box *page_frame(const std::string &glyph, const std::string &title, const std::string &subtitle);
    void page_home(Box *b);
    void page_integr(Box *b);
    void page_deploy(Box *b);
    void page_look(Box *b);
    void page_roblox(Box *b);
    void page_flagset(Box *b);
    void page_flags(Box *b);
    void page_ext(Box *b);
    void page_manager(Box *b);
    void page_sober(Box *b);
    void page_shortcuts(Box *b);
    void page_news(Box *b);
    void page_about(Box *b);
    void page_search(Box *b);
} A;

// ================================================================ page data (Component.onCompleted)
void App::enter_page() {
    if (page == "home") {
        games = dsb::games();
        if (opt("history") != "0") {
            Json h = dsb::history();
            std::vector<Json> v(h.items().begin(), h.items().end());
            std::stable_sort(v.begin(), v.end(), [](const Json &p, const Json &q) { return p["last"].i() > q["last"].i(); });
            recent = Json::arr();
            for (size_t i = 0; i < v.size() && i < 8; i++) recent.push(v[i]);
        }
    } else if (page == "deploy") {
        hw = dsb::gpu(); hw_known = true;
        sk::work::run([] {}, [] {});
        auto *l = new Json, *d = new Json;
        sk::work::run([l] { *l = dsb::handler_status(); }, [this, l] { if (page == "deploy") { links = *l; rebuild(); } delete l; });
        sk::work::run([d] { *d = dsb::storage(); }, [this, d] { if (page == "deploy") { disk = *d; rebuild(); } delete d; });
    } else if (page == "manager") {
        auto *d = new Json;
        sk::work::run([d] { *d = dsb::storage(); }, [this, d] { if (page == "manager") { disk = *d; rebuild(); } delete d; });
    } else if (page == "roblox") {
        auto *g = new Json;
        sk::work::run([g] { *g = dsb::gbs_status(); }, [this, g] { if (page == "roblox") { gbs = *g; rebuild(); } delete g; });
    } else if (page == "integr") {
        cmds = dsb::integrations(); cmds_loaded = true;
    } else if (page == "shortcuts") {
        sc = dsb::shortcuts();
    } else if (page == "news") {
        news = dsb::news();
    }
}

// ================================================================ frame
Box *App::page_frame(const std::string &glyph, const std::string &title, const std::string &subtitle) {
    auto *outer = column(0);
    auto *col = outer->add<Box>(Box::Column, 6);
    col->pad[0] = 26; col->pad[1] = 32; col->pad[2] = 56; col->pad[3] = 32;
    auto *head = hrow(col, 14);
    head->pad[2] = 12;
    if (!glyph.empty()) head->add<Tile>(glyph, 44);
    auto *tc = head->add<Box>(Box::Column, 2);
    tc->stretch = 1;
    tc->valign = Align::Center;
    txt(tc, title, 26, Weight::SemiBold, Tone::Primary, false);
    if (!subtitle.empty()) txt(tc, subtitle, 13, Weight::Normal, Tone::Secondary);
    return col;
}

void App::build_sidebar() {
    sidebar->clear();
    auto *h = hrow(sidebar, 10);
    h->pad[3] = 6; h->pad[2] = 10;
    app_icon(h, 30);
    txt(h, "DelayStrap", 17, Weight::SemiBold, Tone::Primary, false)->valign = Align::Center;
    for (auto &g : NAV) {
        bool more = std::string(g.g) == "더 보기";
        bool has_cur = false;
        for (auto &e : g.items) if (page == e.id) has_cur = true;
        bool open = !more || more_open || has_cur;
        if (more) {
            auto *hw = sidebar->add<Box>(Box::Row);
            hw->pad[0] = 8;
            // a real chevron glyph (the text carets ˄ ˅ were a few px tall)
            auto *hb = hw->add<Button>(tr(g.g), [this] { more_open = !more_open; rebuild(); });
            hb->glyph = open ? "chevron-up" : "chevron-down";
            hb->variant = Button::Ghost;
            hb->halign = Align::Start;
            hb->font_size = 12;
        } else {
            auto *lb = sidebar->add<Box>(Box::Row);
            lb->pad[0] = &g == &NAV[0] ? 2 : 12; lb->pad[2] = 4; lb->pad[3] = 10;
            txt(lb, tr(g.g), 12, Weight::Normal, Tone::Secondary, false);
        }
        if (!open) continue;
        for (auto &e : g.items) {
            std::string id = e.id;
            auto *n = sidebar->add<NavItem>(tr(e.t), e.glyph, [this, id] { go(id); });
            n->settings_style = true;
            n->selected = query.empty() && page == id;     // a search shows no page as the current one
            n->fixed_h = 36;
        }
    }
}

void App::build_wizard() {
    wizard_box->clear();
    wizard_box->add<Spacer>(0, 1);
    auto *col = wizard_box->add<Box>(Box::Column, 10);
    col->halign = Align::Center;
    col->valign = Align::Center;
    col->fixed_w = 620;
    auto *ih = hrow(col);
    ih->halign = Align::Center;
    app_icon(ih, 64);
    auto *t = txt(col, tr("DelayStrap에 오신 것을 환영합니다"), 26, Weight::SemiBold, Tone::Primary, false);
    t->halign = Align::Center;
    auto *s = txt(col, tr("DelayOS는 Sober로 Roblox를 실행합니다. Sober는 VinegarHQ가 만든 무료 비공식 프로그램이며, 처음 한 번 Flathub에서 설치한 뒤 Roblox 앱을 내려받습니다. 설정은 나중에 언제든 바꿀 수 있습니다."), 13, Weight::Normal, Tone::Secondary);
    s->text_align = Align::Center;
    if (!pending_uri.empty()) { auto *w = txt(col, tr("웹사이트에서 연 게임이 기다리고 있습니다"), 12, Weight::Normal, Tone::Accent, false); w->halign = Align::Center; }
    auto *r = hrow(col, 12);
    for (int i = 0; i < 2; i++) {
        bool main = i == 0;
        auto *c = r->add<Card>();
        c->clickable = c->hoverable = true;
        c->stretch = 1;
        c->fixed_w = 0;   // Q11: the row is shared equally, not by the length of each text
        c->fixed_h = 148;
        c->spacing = 6;
        c->selected = main;
        c->add<Tile>(main ? (installed() ? "power" : "package") : "monitor", 40);
        c->add<Spacer>(0, 1);
        txt(c, main ? (installed() ? tr("Roblox 실행") : tr("Roblox 설치 및 실행")) : tr("설정 둘러보기"), 16, Weight::SemiBold, Tone::Primary, false);
        sub(c, main ? (installed() ? tr("바로 플레이합니다") : tr("Sober를 설치한 뒤 Roblox를 시작합니다")) : tr("프리셋, 바로 가기, 모드, 외관을 먼저 살펴봅니다"));
        c->clicked = [this, main] {
            Loop::get().defer([this, main] {
                set_ui("setupDone", true);
                wizard = false;
                open_page(main ? "home" : "sober");
                if (main) play(pending_uri);
            });
        };
    }
    auto *ab = button(col, tr("프로그램 정보"), [this] { Loop::get().defer([this] { set_ui("setupDone", true); wizard = false; open_page("about"); }); }, Button::Subtle);
    ab->halign = Align::Center;
    wizard_box->add<Spacer>(0, 1);
}

void App::build() {
    if (!win) return;
    wizard_box->set_visible(wizard);
    main_box->set_visible(!wizard);
    if (wizard) { build_wizard(); win->request_layout(); return; }
    build_sidebar();
    top_title->set_text(query.empty() ? title_of(page) : tr("설정 검색"));
    b_back->set_enabled(!back.empty());
    b_fwd->set_enabled(!fwd.empty());
    float off = built_page == page + query ? scroll->offset() : 0;
    Box *b;
    if (!query.empty()) { b = page_frame("", tr("설정 검색"), ""); page_search(b); }
    else if (page == "home") { b = page_frame("gamepad", "DelayStrap", tr("Sober로 Roblox를 실행합니다. 웹사이트의 [플레이] 버튼도 여기로 연결됩니다.")); page_home(b); }
    else if (page == "integr") { b = page_frame("web", tr("연동 기능"), tr("Roblox와 함께 동작하는 기능입니다.")); page_integr(b); }
    else if (page == "deploy") { b = page_frame("power", tr("배포"), tr("Roblox를 시작할 때 DelayStrap이 적용하는 옵션입니다.")); page_deploy(b); }
    else if (page == "look") { b = page_frame("contrast", tr("외관"), tr("로블록스 런처 창을 꾸밉니다.")); page_look(b); }
    else if (page == "roblox") { b = page_frame("sun", tr("Roblox 설정"), tr("프레임 제한 해제와 Roblox 설정 파일(GlobalBasicSettings_13.xml)을 직접 바꿉니다. Roblox를 끈 상태에서 바꾸세요.")); page_roblox(b); }
    else if (page == "flagset") { b = page_frame("sun", tr("FastFlag 설정"), tr("Roblox가 허용한 Fast Flag만 보여 줍니다. 다음에 Roblox를 시작할 때 적용됩니다.")); page_flagset(b); }
    else if (page == "flags") { b = page_frame("terminal", tr("FastFlag 편집기"), tr("Roblox 엔진 옵션입니다. Roblox가 허용한 플래그만 쓸 수 있습니다.")); page_flags(b); }
    else if (page == "ext") { b = page_frame("package", tr("확장 기능"), tr("Roblox와 함께 쓸 수 있는 Linux 도구입니다. 필수는 아닙니다.")); page_ext(b); }
    else if (page == "manager") { b = page_frame("hdd", tr("관리자"), tr("Roblox 클라이언트를 설치하고 업데이트하고 복구합니다.")); page_manager(b); }
    else if (page == "sober") { b = page_frame("monitor", tr("설정"), tr("Sober 설정 파일(config.json)을 바꿉니다. 바꾸기 전 파일은 자동으로 백업됩니다.")); page_sober(b); }
    else if (page == "shortcuts") { b = page_frame("swap", tr("바로 가기"), tr("로블록스를 쉽게 실행할 수 있는 바로 가기를 만듭니다.")); page_shortcuts(b); }
    else if (page == "news") { b = page_frame("bag", tr("뉴스"), tr("DelayStrap 업데이트 소식")); page_news(b); }
    else { b = page_frame("shield", tr("프로그램 정보"), std::string("DelayStrap ") + VERSION + " · DelayOS"); page_about(b); }
    scroll->set_content(b->parent() ? b->parent() : b);
    built_page = page + query;
    win->request_layout();
    if (off > 0) scroll->scroll_to(off, false);
    bd->update();
    bd->tick();
}

// ================================================================ pages
void App::page_search(Box *b) {
    std::string q = sk::lower(query);
    int n = 0;
    for (auto &[words, id] : INDEX) {
        std::string w = tr(words);
        if (!sk::contains(sk::lower(w), q)) continue;
        n++;
        std::string pid = id;
        // the page and where it is in the sidebar, as the glyph and group (not the search words themselves)
        std::string grp, gl;
        for (auto &g : NAV) for (auto &e : g.items) if (pid == e.id) { grp = tr(g.g); gl = e.glyph; }
        auto *r = srow(b, title_of(id), grp, gl);
        r->chevron = true;
        r->clicked = [this, pid] { Loop::get().defer([this, pid] { query.clear(); search->set_text(""); go(pid); }); };
    }
    if (!n) sub(b, tr("결과 없음"));
}

void App::page_home(Box *b) {
    bool can_play = job.empty() && !setup_active;
    // play card
    auto *card = b->add<Box>(Box::Row, 18);
    card->padding(22);
    card->radius = theme::T::rMd;
    card->bg = theme::get().accent.with_alpha(theme::get().dark ? .26f : .14f);
    app_icon(card, 72);
    auto *mid = card->add<Box>(Box::Column, 4);
    mid->stretch = 1;
    mid->valign = Align::Center;
    txt(mid, "Roblox Player", 20, Weight::SemiBold, Tone::Primary, false);
    std::string status;
    if (setup_active) {
        static const std::map<std::string, const char *> D = {
            {"install", "Sober를 설치하는 중…"}, {"terms", "Sober를 준비하는 중…"}, {"download", "Roblox를 내려받는 중…"},
            {"configure", "설정을 적용하는 중…"}, {"start", "Roblox를 시작하는 중…"}, {"manual", "Sober 창에서 설정을 마쳐 주세요."},
            {"error", "설정을 마치지 못했습니다."}};
        auto it = D.find(setup_stage);
        status = !setup_text.empty() ? setup_text : it != D.end() ? tr(it->second) : "";
        if (setup_percent >= 0 && setup_stage != "error") status += " " + std::to_string((int)std::lround(setup_percent)) + "%";
    } else if (job == "install") {
        status = tr("Sober 설치 중… ") + (frac >= 0 ? std::to_string((int)std::lround(frac * 100)) + "%" : "");
    } else if (!installed()) {
        status = tr("Sober가 아직 설치되지 않았습니다. 처음 한 번 Flathub에서 내려받습니다.");
    } else {
        static const std::map<std::string, const char *> P = {{"latency", "저지연"}, {"balanced", "균형"}, {"quality", "고화질"}, {"potato", "저사양"}};
        auto it = P.find(opt("preset"));
        status = "Sober " + st["version"].str() + " · " + tr(it != P.end() ? it->second : "저지연") + tr(" 프리셋") +
                 (opt("vsync") == "1" ? tr(" · 수직 동기화") : tr(" · 수직 동기화 끔"));
    }
    sub(mid, status)->set_size(13);
    if ((job == "install" && !setup_active) || (setup_active && setup_stage != "error" && setup_stage != "manual")) {
        auto *pb = mid->add<ProgressBar>();
        double v = setup_active ? setup_percent / 100.0 : frac;
        pb->indeterminate = v < 0;
        pb->set_value(std::max(0.0, v));
    }
    if (!pending_uri.empty() && !setup_active) txt(mid, tr("웹사이트에서 연 게임이 기다리고 있습니다"), 12, Weight::Normal, Tone::Accent, false);
    if (setup_active) {
        auto *c = button(card, setup_stage == "error" ? tr("닫기") : tr("취소"), [this] { Loop::get().defer([this] { setup_cancel(); }); });
        c->fixed_w = 92; c->fixed_h = 36;
    } else {
        auto *p = button(card, installed() ? tr("플레이") : tr("설치 후 플레이"), [this] {
            Loop::get().defer([this] { if (installed()) play(pending_uri); else { play_after_install = true; ask_install(); } });
        }, Button::Accent);
        p->glyph = installed() ? "power" : "package";
        p->min_w = 132; p->fixed_h = 44; p->font_size = 15;
        p->set_enabled(job.empty());
    }

    // 최근 플레이
    if (recent.size()) {
        auto *h = hrow(b);
        auto *hh = h->add<SectionHeader>(tr("최근 플레이"));
        hh->stretch = 1;
        button(h, tr("기록 지우기"), [this] {
            Dialog::open(win, tr("최근 플레이 기록을 지울까요?"), tr("홈의 최근 플레이 목록과 플레이 시간이 모두 지워집니다. 게임과 계정에는 영향이 없습니다."),
                         {tr("취소"), tr("지우기")}, [this](int i) { if (i == 1) { dsb::history_clear(); recent = Json::arr(); rebuild(); } }, 1, 0);
        }, Button::Subtle);
        double now = (double)time(nullptr);
        auto ago = [now](long long t) -> std::string {
            if (!t) return "";
            double d = std::max(0.0, now - (double)t);
            if (d < 60) return tr("방금 전");
            if (d < 3600) return pfx(tr("%1분 전"), std::to_string((int)(d / 60)));
            if (d < 86400) return pfx(tr("%1시간 전"), std::to_string((int)(d / 3600)));
            if (d < 86400 * 7) return pfx(tr("%1일 전"), std::to_string((int)(d / 86400)));
            if (d < 86400 * 30) return pfx(tr("%1주 전"), std::to_string((int)(d / (86400 * 7))));
            if (d < 86400 * 365) return pfx(tr("%1개월 전"), std::to_string((int)(d / (86400 * 30))));
            return pfx(tr("%1년 전"), std::to_string((int)(d / (86400 * 365))));
        };
        auto played = [](long long secs) -> std::string {
            long long m = secs / 60;
            if (m < 1) return tr("1분 미만");
            if (m < 60) return pfx(tr("%1분"), std::to_string(m));
            if (m % 60) return sk::replace_all(pfx(tr("%1시간 %2분"), std::to_string(m / 60)), "%2", std::to_string(m % 60));
            return pfx(tr("%1시간"), std::to_string(m / 60));
        };
        Box *line = nullptr;
        for (size_t i = 0; i < recent.size(); i++) {
            if (i % 3 == 0) line = hrow(b);
            const Json &e = recent[i];
            std::string place = e["place"].str();
            auto *c = line->add<Card>();
            c->dir = Box::Row;
            c->spacing = 10;
            c->padding(10, 10);
            c->fixed_w = 264; c->fixed_h = 64;
            c->clickable = c->hoverable = true;
            if (!can_play) c->set_enabled(false);
            c->clicked = [this, place] { Loop::get().defer([this, place] { if (job.empty() && !setup_active) play("roblox://experiences/start?placeId=" + place); }); };
            c->add<Tile>("gamepad", 36);
            auto *tc = c->add<Box>(Box::Column, 1);
            tc->stretch = 1;
            tc->valign = Align::Center;
            auto *n = txt(tc, e["name"].str().empty() ? pfx(tr("장소 %1"), place) : e["name"].str(), 13, Weight::Normal, Tone::Primary, false);
            n->wrap = false;
            auto *s = sub(tc, ago(e["last"].i()) + " · " + played(e["secs"].i()));
            s->wrap = false;
            s->wrap = false;
            auto *x = c->add<IconButton>("cross", [this, place] {
                Loop::get().defer([this, place] {
                    if (dsb::history_remove(place)["ok"].b()) enter_page(); else toast(tr("지우지 못했습니다"), "cross");
                    rebuild();
                });
            });
            x->box = 24; x->icon_size = 11;
            x->valign = Align::Center;
        }
    }

    header(b, tr("내 게임"));
    if (!games.size())
        sub(b, tr("바로 가기 › 게임 바로 가기에서 Place ID나 비공개 서버 링크로 게임을 추가하면 여기서 바로 들어갈 수 있습니다."));
    Box *line = nullptr;
    for (size_t i = 0; i < games.size(); i++) {
        const Json &g = games[i];
        if (!g.is_obj()) continue;
        if (i % 4 == 0) line = hrow(b);
        std::string uri = g["uri"].str();
        bool priv = g["kind"].str() == "private";
        auto *c = line->add<Card>();
        c->dir = Box::Row;
        c->spacing = 10;
        c->padding(10);
        c->fixed_w = 196; c->fixed_h = 64;
        c->clickable = c->hoverable = true;
        c->clicked = [this, uri] { Loop::get().defer([this, uri] { play(uri); }); };
        c->add<Tile>(priv ? "shield" : "gamepad", 36);
        auto *tc = c->add<Box>(Box::Column, 1);
        tc->stretch = 1;
        tc->valign = Align::Center;
        txt(tc, g["name"].str(), 13, Weight::Normal, Tone::Primary, false)->wrap = false;
        sub(tc, priv ? tr("비공개 서버") : "Place " + g["place"].str())->wrap = false;
    }

    header(b, tr("빠른 설정"));
    auto *r1 = srow(b, tr("설정"), tr("프리셋, 렌더러(Vulkan/OpenGL), 그래픽 최적화, GameMode"), "monitor");
    r1->chevron = true;
    r1->clicked = [this] { Loop::get().defer([this] { go("sober"); }); };
    auto *r2 = srow(b, tr("관리자"), installed() ? "Sober " + st["version"].str() + tr(" · 업데이트, 복구, 제거") : tr("Sober 설치"), "hdd");
    r2->chevron = true;
    r2->clicked = [this] { Loop::get().defer([this] { go("manager"); }); };
}

// common helpers of several pages
void set_key(const std::string &k, const Json &v) {
    Json r = dsb::set_key(k, v);
    if (r["ok"].b()) A.load(); else { A.toast(r["error"].str(tr("저장하지 못했습니다")), "cross"); A.rebuild(); }
}
void set_opt_sw(const std::string &k, bool on) {
    Json r = dsb::set_opt(k, on ? "1" : "0");
    if (!r["ok"].b()) A.toast(tr("저장하지 못했습니다"), "cross");
    A.load();
}
Toggle *key_toggle(const char *k) { std::string key = k; return toggle(A.st["cfg"][k].b(), [key](bool on) { Loop::get().defer([key, on] { set_key(key, on); }); }); }

void App::page_integr(Box *b) {
    const Json &c = st["cfg"];
    header(b, tr("활동"));
    srow(b, tr("서버 위치 보기"), tr("게임에 들어가면 접속한 서버의 위치를 알려 줍니다(Sober 기능)"), "web", key_toggle("server_location_indicator_enabled"));
    srow(b, tr("게임을 나가면 Sober 닫기"), tr("끄면 게임에서 나와도 Roblox 앱 화면에 머뭅니다"), "power", key_toggle("close_on_leave"));
    header(b, tr("플레이 기록"));
    srow(b, tr("최근 플레이 기록"), tr("홈에 최근에 플레이한 게임과 플레이 시간을 보여 줍니다"), "gamepad",
         toggle(opt("history") != "0", [](bool on) { Loop::get().defer([on] { set_opt_sw("history", on); }); }));
    auto *hn = srow(b, tr("게임 이름 가져오기"), tr("roblox.com에 장소 번호를 보내 공개된 게임 이름을 물어봅니다. 끄면 '장소 번호'로만 보입니다"), "web",
                    toggle(opt("history_names") != "0", [](bool on) { Loop::get().defer([on] { set_opt_sw("history_names", on); }); }));
    hn->set_enabled(opt("history") != "0");
    srow(b, tr("게임 참가·나가기 알림"), tr("게임에 들어가거나 나올 때 바탕 화면 알림으로 알려 줍니다"), "speaker",
         toggle(opt("notify_join") == "1", [](bool on) { Loop::get().defer([on] { set_opt_sw("notify_join", on); }); }));
    header(b, "Discord");
    srow(b, tr("게임 활동 표시 (Rich Presence)"), tr("Discord 프로필에 지금 하는 게임을 보여 줍니다(Sober 기능, Discord 앱 필요)"), "web", key_toggle("discord_rpc_enabled"));
    auto *jr = srow(b, tr("참가 허용"), tr("친구가 Discord에서 [참가] 버튼으로 같은 서버에 들어올 수 있습니다"), "web", key_toggle("discord_rpc_show_join_button"));
    jr->set_enabled(c["discord_rpc_enabled"].b());
    if (c["discord_rpc_enabled"].b()) {       // preview of what Discord shows
        auto *pv = b->add<Box>(Box::Row, 12);
        pv->padding(14);
        pv->bg = Color::rgb(0x232428);
        pv->radius = theme::T::rMd;
        pv->fixed_w = 420; pv->halign = Align::Start;
        auto *ib = pv->add<Box>(Box::Column);
        ib->bg = Color::rgb(0x2B2D31); ib->radius = theme::T::rMd; ib->fixed_w = ib->fixed_h = 60; ib->padding(10);
        app_icon(ib, 40);
        auto *tc = pv->add<Box>(Box::Column, 2);
        tc->valign = Align::Center;
        auto *a1 = txt(tc, tr("Roblox 하는 중"), 13, Weight::SemiBold, Tone::Primary, false); a1->color = Color::white(1);
        auto *a2 = txt(tc, tr("게임 이름"), 12, Weight::Normal, Tone::Primary, false); a2->color = Color::rgb(0xB5BAC1);
        auto *a3 = txt(tc, tr("00:12 경과"), 12, Weight::Normal, Tone::Primary, false); a3->color = Color::rgb(0xB5BAC1);
        if (c["discord_rpc_show_join_button"].b()) {
            auto *jb = tc->add<Box>(Box::Row);
            jb->bg = Color::rgb(0x4E5058); jb->radius = theme::T::rXs; jb->padding(3, 14); jb->halign = Align::Start;
            auto *j = txt(jb, tr("참가"), 11, Weight::Normal, Tone::Primary, false); j->color = Color::white(1);
        }
    }
    header(b, tr("사용자 정의 연동 기능"));
    sub(b, tr("Roblox를 시작할 때 함께 실행할 명령입니다(한 줄에 하나). 예: obs --startreplaybuffer"));
    auto save = [this] { Json r = dsb::set_integrations(cmds); toast(r["ok"].b() ? tr("저장했습니다") : tr("저장하지 못했습니다"), r["ok"].b() ? "check" : "cross"); rebuild(); };
    for (size_t i = 0; i < cmds.size(); i++) {
        auto *bt = new Button(tr("삭제"), [this, i, save] { Loop::get().defer([this, i, save] { if (i < cmds.size()) cmds.erase(cmds.begin() + i); save(); }); });
        bt->valign = Align::Center;
        srow(b, cmds[i], "", "terminal", bt);
    }
    auto *r = hrow(b);
    auto *f = r->add<Field>(tr("명령 추가"));
    f->stretch = 1;
    auto *add = button(r, tr("추가"), {}, Button::Accent);
    auto doadd = [this, f, save] {
        std::string t = sk::strip(f->text());
        if (t.empty()) return;
        Loop::get().defer([this, t, save] { cmds.push_back(t); save(); });
    };
    add->clicked = doadd;
    f->submitted = doadd;
}

bool cpus_ok(const std::string &v) {
    if (v.empty()) return true;
    long n = A.hw["cpus"].i(1);
    for (auto &part : sk::split(v, ',')) {
        auto d = part.find('-');
        std::string a = part.substr(0, d), bb = d == std::string::npos ? "" : part.substr(d + 1);
        auto dig = [](const std::string &s) { return !s.empty() && s.size() < 9 && std::all_of(s.begin(), s.end(), ::isdigit); };
        if (!dig(a) || (d != std::string::npos && !dig(bb))) return false;
        long x = atol(a.c_str()), y = bb.empty() ? x : atol(bb.c_str());
        if (y < x || (A.hw_known && y >= n)) return false;
    }
    return true;
}
bool mem_ok(const std::string &v) {
    if (v.empty()) return true;
    if (v.size() > 9 || !std::all_of(v.begin(), v.end(), ::isdigit)) return false;
    long n = atol(v.c_str()), m = A.hw["memGB"].i(0);
    return n >= 1 && (!A.hw_known || m <= 0 || n <= m);
}
// LaunchPage commit(): checked value -> launch.conf; a wrong one shows why and goes back to the saved value
void commit(Field *f, const std::string &key, bool (*ok)(const std::string &), const std::string &msg) {
    std::string v;
    for (char ch : f->text()) if (!isspace((unsigned char)ch)) v += ch;
    if (v == A.opt(key.c_str())) return;
    if (!ok(v)) { A.toast(msg, "cross"); A.rebuild(); return; }
    dsb::set_opt(key, v);
    A.load();
}

void App::page_deploy(Box *b) {
    auto sw = [this](const char *k, bool on_when_one = true) {
        std::string key = k;
        bool on = on_when_one ? opt(k) == "1" : opt(k) != "0";
        return toggle(on, [key](bool v) { Loop::get().defer([key, v] { dsb::set_opt(key, v ? "1" : "0"); A.load(); }); });
    };
    header(b, tr("일반"));
    srow(b, tr("수직 동기화"), tr("끄면 프레임이 완성되는 즉시 화면에 나옵니다(지연 최소, 찢김이 보일 수 있음). VRR 모니터에서는 찢김 없이 동작합니다."), "monitor", sw("vsync"));
    srow(b, tr("전체 화면 모드 (gamescope)"), tr("gamescope 안에서 즉시 플립으로 실행합니다"), "monitor", sw("gamescope"));
    srow(b, tr("다른 Roblox 닫기"), tr("시작할 때 이미 실행 중인 Sober를 종료합니다(여러 개 동시 실행은 Roblox가 금지)"), "cross", sw("kill"));
    srow(b, tr("플레이 후 DelayStrap 닫기"), tr("플레이를 누르면 이 창을 닫습니다. 게임 중에는 DelayStrap이 실행되지 않습니다(CPU 0%)."), "power", sw("close", false));

    header(b, tr("리소스 제어"));
    auto *gm = new Button(tr("GameMode 설정"), [this] { Loop::get().defer([this] { go("sober"); }); });
    gm->valign = Align::Center;
    srow(b, tr("게임 모드"), tr("Sober의 GameMode가 켜져 있으면 게임 동안 DelayOS 게임 모드(성능 전원, 게임 스케줄러, X3D V-Cache 코어 우선, 우선순위 상승)가 적용됩니다."), "gamepad", gm)->set_subtitle_lines(3);     // the longest description of the app
    long cpus = hw["cpus"].i(1), mem = hw["memGB"].i(0);
    auto *cf = new Field(tr("자동"));
    cf->set_text(opt("cpus"));
    cf->fixed_w = 120; cf->valign = Align::Center;
    std::string cmsg = hw_known ? tr("CPU 번호는 0부터 ") + std::to_string(cpus - 1) + tr("까지 입력하세요 (예: 0-") + std::to_string(cpus - 1) + tr(" 또는 0,2,4)")
                                : tr("CPU 번호를 0-7 또는 0,2,4처럼 입력하세요");
    cf->finished = [cf, cmsg] { commit(cf, "cpus", cpus_ok, cmsg); };
    srow(b, tr("CPU 코어 제한"), tr("비우면 자동(GameMode가 X3D/P-코어를 고릅니다). 예: 0-7 (CPU ") + std::to_string(cpus) + tr("개)"), "hdd", cf);
    auto *mf = new Field(tr("제한 없음"));
    mf->set_text(opt("mem"));
    mf->fixed_w = 120; mf->valign = Align::Center;
    std::string mmsg = hw_known && mem > 0 ? tr("메모리 제한은 1부터 ") + std::to_string(mem) + tr("까지의 GB 수로 입력하세요") : tr("메모리 제한은 1 이상의 GB 수로 입력하세요");
    mf->finished = [mf, mmsg] { commit(mf, "mem", mem_ok, mmsg); };
    srow(b, tr("메모리 제한"), tr("Roblox가 쓸 수 있는 최대 메모리(GB). 비우면 제한 없음 (전체 ") + std::to_string(mem) + " GB)", "hdd", mf);

    if (hw["nvidia"].b()) {
        header(b, "NVIDIA");
        std::vector<std::string> fv = {"1", "2", "3", "app"};
        int fi = int(std::find(fv.begin(), fv.end(), opt("nvframes").empty() ? "1" : opt("nvframes")) - fv.begin());
        srow(b, tr("저지연 모드 (대기 프레임)"), tr("드라이버가 미리 준비하는 프레임 수. 1 = 최저 지연(NVIDIA 제어판의 '저지연 모드: 켜기'에 해당)"), "monitor",
             dropdown({tr("1 (최저 지연)"), "2", "3", tr("앱 설정")}, fi < 4 ? fi : 0, [fv](int i) { Loop::get().defer([fv, i] { dsb::set_opt("nvframes", fv[i]); A.load(); }); }));
        std::vector<std::string> tv = {"", "1", "0"};
        int ti = int(std::find(tv.begin(), tv.end(), opt("nvthreaded")) - tv.begin());
        srow(b, tr("스레드 최적화"), tr("OpenGL 렌더러에서만 효과가 있습니다"), "monitor",
             dropdown({tr("자동"), tr("켬"), tr("끔")}, ti < 3 ? ti : 0, [tv](int i) { Loop::get().defer([tv, i] { dsb::set_opt("nvthreaded", tv[i]); A.load(); }); }));
    }

    header(b, tr("정리"));
    auto clean = [this](const char *what, int days) {
        std::string w = what;
        return [this, w, days] {
            auto *r = new Json;
            sk::work::run([r, w, days] { *r = dsb::cleanup(w, days); }, [this, r] {
                toast(mb((double)(*r)["removed"].i()) + tr(" 정리했습니다"), "check");
                delete r;
                if (page == "deploy") enter_page();
            });
        };
    };
    auto *c1 = new Button(tr("정리"), clean("cache", 0)); c1->valign = Align::Center;
    srow(b, tr("Sober 캐시"), disk.is_obj() ? mb((double)disk["cache"].i()) : tr("확인 중…"), "hdd", c1);
    auto *c2 = new Button(tr("정리"), clean("logs", 7)); c2->valign = Align::Center;
    srow(b, tr("7일보다 오래된 로그"), disk.is_obj() ? tr("로그 전체 ") + mb((double)disk["logs"].i()) : tr("확인 중…"), "terminal", c2);

    header(b, tr("웹사이트 연결"));
    std::string ls;
    if (!links.is_obj()) ls = tr("확인 중…");
    else if (links["ours"].b()) ls = tr("DelayStrap으로 열립니다 (창 없이 바로 시작)");
    else {
        std::vector<std::string> hs;
        for (auto &[k, v] : links["handlers"].fields()) hs.push_back(v.str().empty() ? tr("없음") : v.str());
        ls = tr("다른 앱이 열고 있습니다: ") + sk::join(hs, ", ");
    }
    Widget *lc = nullptr;
    if (links.is_obj() && !links["ours"].b()) {
        auto *bt = new Button(tr("DelayStrap으로 열기"), [this] {
            auto *r = new Json;
            sk::work::run([r] { dsb::set_handler(); *r = dsb::handler_status(); }, [this, r] { if (page == "deploy") { links = *r; rebuild(); } delete r; });
        });
        bt->variant = Button::Accent; bt->valign = Align::Center;
        lc = bt;
    }
    srow(b, tr("roblox.com의 [플레이] 버튼"), ls, "web", lc);

    header(b, tr("문제 해결"));
    auto *db = new Button(tr("진단"), [this] {
        diag = Json::arr();
        rebuild();
        auto *r = new Json;
        sk::work::run([r] { *r = dsb::health(); }, [this, r] { if (page == "deploy") { diag = r->is_arr() ? *r : Json::arr(); if (!diag.size()) diag.push(Json::obj()); rebuild(); } delete r; });
    });
    db->valign = Align::Center;
    srow(b, tr("문제 진단"), diag.is_null() ? tr("그래픽 오류·Cloudflare 차단·연결 문제를 확인합니다") : (diag.size() == 0 ? tr("확인 중…") : ""), "check", db);
    for (auto &d : diag.items()) {
        if (!d["text"].is_str()) continue;
        std::string t = d["text"].s();
        auto p = t.find(". ");
        std::string ttl = p == std::string::npos ? t : t.substr(0, p);
        std::string rest = p == std::string::npos ? "" : t.substr(p + 2);
        if (d["fix"].str() == "dns") rest += tr("  해결: 네트워크 설정에서 DNS를 1.1.1.1 / 1.0.0.1 로 바꾸세요");
        Widget *fx = nullptr;
        if (d["fix"].str() == "nvidia") {
            auto *bt = new Button(tr("확장 설치"), [this] {
                if (fixing) return;
                fixing = true;
                toast(tr("설치 중… 몇 분 걸릴 수 있습니다"), "check");
                auto *r = new Json;
                sk::work::run([r] { *r = dsb::fix_nvidia(); }, [this, r] {
                    fixing = false;
                    toast((*r)["ok"].b() ? tr("설치했습니다. 다시 실행해 보세요") : tr("실패: ") + (*r)["error"].str(), (*r)["ok"].b() ? "check" : "cross");
                    delete r;
                    rebuild();
                });
            });
            bt->variant = Button::Accent; bt->valign = Align::Center;
            bt->set_enabled(!fixing);
            fx = bt;
        }
        srow(b, ttl, rest, d["level"].str() == "ok" ? "check" : "cross", fx);
    }
    auto *lg = srow(b, tr("로그 열기"), "~/.var/app/org.vinegarhq.Sober/data/sober/sober_logs", "terminal");
    lg->chevron = true;
    lg->clicked = [] { open_url("file://" + dsb::logs_dir()); };
    auto *sc2 = srow(b, tr("Sober 자체 설정 창"), tr("Sober에 들어 있는 설정 창을 엽니다"), "monitor");
    sc2->chevron = true;
    sc2->set_enabled(installed());
    sc2->clicked = [] { sk::detach({"flatpak", "run", "org.vinegarhq.Sober", "config"}); };
}

void App::page_look(Box *b) {
    auto ut = [this](const char *k) { std::string key = k; return toggle(ui[k].b(), [this, key](bool on) { Loop::get().defer([this, key, on] { set_ui(key, on); }); }); };
    header(b, tr("배경 및 UI"));
    // a low-end PC (hardware tier low/potato) never draws these: say so, instead of a toggle that seems to do nothing
    std::string off = tr("이 PC는 저사양 모드라 효과가 꺼져 있습니다");
    auto *t_snow = ut("snow"), *t_glow = ut("glow");
    if (low_end()) { t_snow->set_enabled(false); t_glow->set_enabled(false); }
    srow(b, tr("배경 눈 효과"), low_end() ? off : tr("배경에 눈이 은은하게 내립니다"), "sun", t_snow);
    srow(b, tr("그러데이션 움직임"), low_end() ? off : tr("강조색 빛이 마우스 포인터를 따라 움직입니다"), "contrast", t_glow);
    srow(b, tr("부드러운 스크롤"), tr("마우스 휠 스크롤에 애니메이션을 적용합니다"), "swap", ut("smooth"));
    std::string bg = ui["bg"].str();
    auto *ctl = row(8);
    button(ctl, tr("찾기"), [this] {
        portal::ChooserOptions o;
        o.title = tr("배경 이미지");
        o.filters = {{tr("이미지 및 GIF (*.png *.jpg *.jpeg *.webp *.gif)"), {"*.png", "*.jpg", "*.jpeg", "*.webp", "*.gif"}}};
        portal::choose_file(o, [this](std::vector<std::string> f) { if (!f.empty()) set_ui("bg", portal::uri_to_path(f[0]).empty() ? f[0] : portal::uri_to_path(f[0])); });
    });
    if (!bg.empty()) button(ctl, tr("없애기"), [this] { Loop::get().defer([this] { set_ui("bg", ""); }); });
    srow(b, tr("사용자 지정 배경"), bg.empty() ? tr("이미지 또는 GIF를 배경으로 씁니다") : bg, "monitor", ctl);
    if (!bg.empty()) {
        auto slider_row = [&](const std::string &label, const char *key, float from, float to) {
            auto *r = hrow(b, 12);
            r->pad[3] = 16; r->pad[1] = 16;
            auto *l = txt(r, label, 13, Weight::Normal, Tone::Primary, false); l->fixed_w = 140; l->valign = Align::Center;
            float v = (float)ui[key].d();
            auto *val = txt(r, "", 12, Weight::Normal, Tone::Secondary, false);
            auto *s = new Slider(from, to, v);
            r->remove(val);
            r->adopt(s);
            s->stretch = 1;
            s->valign = Align::Center;
            auto *vl = txt(r, std::to_string((int)std::lround(v * 100)) + "%", 12, Weight::Normal, Tone::Secondary, false);
            vl->fixed_w = 44; vl->valign = Align::Center;
            std::string k = key;
            s->changed = [vl](float x) { vl->set_text(std::to_string((int)std::lround(x * 100)) + "%"); };
            s->released = [this, k](float x) { Loop::get().defer([this, k, x] { set_ui(k, std::round(x * 100) / 100.0); }); };
        };
        slider_row(tr("불투명도"), "bgOpacity", .1f, 1);
        slider_row(tr("어두운 오버레이"), "bgDim", 0, .9f);
        srow(b, tr("모든 페이지에 표시"), "", "", ut("bgEverywhere"));
    }
    header(b, tr("창"));
    std::vector<std::string> tv = {"system", "dark", "light"};
    int ti = int(std::find(tv.begin(), tv.end(), ui["theme"].str("system")) - tv.begin());
    srow(b, tr("테마"), tr("시스템 = DelayOS 설정의 밝게/어둡게를 따릅니다"), "moon",
         dropdown({tr("시스템"), tr("어둡게"), tr("밝게")}, ti < 3 ? ti : 0, [this, tv](int i) { Loop::get().defer([this, tv, i] { set_ui("theme", tv[i]); apply_theme(); }); }));
    std::vector<int> zs = {90, 100, 110, 125, 150};
    int zi = int(std::find(zs.begin(), zs.end(), (int)ui["zoom"].i(100)) - zs.begin());
    std::vector<std::string> zl;
    for (int z : zs) zl.push_back(std::to_string(z) + "%");
    srow(b, tr("페이지 확대/축소"), tr("런처 화면의 크기"), "font",
         dropdown(zl, zi < 5 ? zi : 1, [this, zs](int i) { Loop::get().defer([this, zs, i] { set_ui("zoom", zs[i]); }); }, 110));
}

void App::page_roblox(Box *b) {
    auto save = [this](const std::string &name, const std::string &value) {
        Json r = dsb::gbs_set(name, value);
        if (r["ok"].b()) toast(tr("저장했습니다"), "check"); else toast(r["error"].str(tr("저장하지 못했습니다")), "cross");
        enter_page();
    };
    bool exists = gbs["exists"].b();
    auto item = [this](const std::string &n) -> const Json * {
        for (auto &x : gbs["items"].items()) if (x["name"].str() == n) return &x;
        return nullptr;
    };
    if (gbs.is_null()) { sub(b, tr("확인 중…")); return; }
    if (!exists) note(b, tr("Roblox 설정 파일이 아직 없습니다. 게임을 한 번 실행해서 들어갔다가 끝낸 뒤 이 화면을 다시 여세요. (파일이 없을 때 Sober가 멈추므로 DelayStrap은 이 파일을 대신 만들지 않습니다.)"), Color::rgb(0xFFBF33));
    if (exists && gbs["running"].b()) note(b, tr("Roblox가 실행 중입니다. 지금 바꾸면 Roblox가 끝날 때 원래 값으로 덮어씁니다. 게임을 끝낸 뒤 바꾸세요."), Color::rgb(0xFF6B6B));
    header(b, tr("프레임 속도"));
    const Json *fps = item("FramerateCap");
    std::string fv = fps ? (*fps)["value"].str() : "";
    auto *ff = new Field("FPS");
    ff->set_text(fv);
    ff->fixed_w = 90; ff->valign = Align::Center;
    ff->finished = [ff, fv, save] { if (ff->text() != fv) Loop::get().defer([t = ff->text(), save] { save("FramerateCap", t); }); };
    auto *fr = srow(b, tr("최대 프레임 속도 (FPS 제한)"),
                    fps ? tr("지금: ") + (atoi(fv.c_str()) <= 0 ? tr("제한 없음") : fv + " FPS") + tr(". 원하는 숫자를 직접 넣거나 아래 버튼을 쓰세요. 모니터 주사율보다 높으면 화면이 찢어질 수 있습니다.")
                        : tr("파일에 FramerateCap이 없습니다"), "sun", ff);
    fr->set_enabled(exists && fps);
    auto *pr = hrow(b);
    pr->set_enabled(exists && fps);
    for (auto &[t, v] : std::vector<std::pair<std::string, std::string>>{{"30", "30"}, {"60", "60"}, {"120", "120"}, {"144", "144"}, {"165", "165"}, {"240", "240"}, {tr("제한 해제"), "0"}})
        button(pr, t, [save, v = v] { Loop::get().defer([save, v] { save("FramerateCap", v); }); })->set_enabled(exists && fps);
    sub(b, tr("FPS 해제용 FastFlag(DFIntTaskSchedulerTargetFps)는 Roblox가 2025년 9월부터 막아서 동작하지 않습니다. 이 설정 파일의 값은 Roblox가 읽습니다. 수직 동기화는 DelayStrap › 실행 옵션에서 끕니다."));
    auto value_field = [save](const Json &it, float w) {
        std::string name = it["name"].str(), v = it["value"].str();
        auto *f = new Field();
        f->set_text(v);
        f->fixed_w = w; f->valign = Align::Center;
        f->finished = [f, name, v, save] { if (f->text() != v) Loop::get().defer([name, t = f->text(), save] { save(name, t); }); };
        return f;
    };
    if (exists) {
        header(b, tr("자주 쓰는 설정"));
        for (auto *n : {"GraphicsQualityLevel", "MasterVolume", "MouseSensitivity"})
            if (const Json *it = item(n)) srow(b, n, (*it)["hint"].str(), "monitor", value_field(*it, 90));
        header(b, tr("모든 설정 (고급)"));
        auto *q = b->add<Field>(tr("설정 이름 검색"));
        q->glyph = "search";
        q->set_text(gbs_q);
        q->changed = [this](const std::string &t) { gbs_q = t; rebuild(); };
        std::string ql = sk::lower(gbs_q);
        for (auto &it : gbs["items"].items()) {
            if (!ql.empty() && !sk::contains(sk::lower(it["name"].str()), ql)) continue;
            std::string name = it["name"].str();
            Widget *ctl;
            if (it["type"].str() == "bool")
                ctl = toggle(it["value"].str() == "true", [name, save](bool on) { Loop::get().defer([name, on, save] { save(name, on ? "true" : "false"); }); });
            else ctl = value_field(it, 130);
            srow(b, name, it["type"].str() + (it["hint"].str().empty() ? "" : " · " + it["hint"].str()), it["known"].b() ? "check" : "terminal", ctl);
        }
        header(b, tr("파일"));
        auto *rb = new Button(tr("되돌리기"), [this] { Loop::get().defer([this] { toast_r(dsb::gbs_restore(), tr("되돌렸습니다"), tr("완료하지 못했습니다")); enter_page(); }); });
        rb->valign = Align::Center;
        srow(b, tr("백업에서 되돌리기"), tr("마지막으로 바꾸기 전 파일로 돌아갑니다 (원본은 .delayos-orig로 따로 보관)"), "swap", rb);
    }
    std::string path = gbs["path"].str();
    auto *ob = new Button(tr("폴더 열기"), [path] { open_url("file://" + dir_of(path)); });
    ob->valign = Align::Center;
    srow(b, tr("파일 위치"), path, "hdd", ob);
}

void App::page_flagset(Box *b) {
    std::map<std::string, Json> f;
    for (auto &x : st["fflags"].items()) f[x["name"].str()] = x["value"];
    auto has = [&f](const char *n) { return f.count(n) > 0; };
    auto set_many = [this](Json m, std::string okmsg) {
        Json r = dsb::set_fflags(m);
        if (r["ok"].b()) {
            std::vector<std::string> kept;
            for (auto &k : r["kept"].items()) kept.push_back(k.str());
            if (!kept.empty()) toast(tr("config.json에 직접 넣은 플래그는 그대로 두었습니다: ") + sk::join(kept, ", "), "check");
            else if (!okmsg.empty()) toast(okmsg, "check");
        } else toast(tr("저장하지 못했습니다"), "cross");
        load();
    };
    auto set1 = [set_many](const std::string &n, Json v) { Json m = Json::obj(); m.set(n, v); set_many(m, ""); };
    header(b, tr("프로필"));
    auto *pr = hrow(b);
    auto prof = [set_many](int p) {
        Json m = Json::obj();
        m.set("FIntDebugForceMSAASamples", p == 2 ? 4 : 1);
        for (auto *k : {"DFIntCSGLevelOfDetailSwitchingDistance", "FIntFRMMaxGrassDistance", "FIntFRMMinGrassDistance"}) m.set(k, p == 0 ? Json(0) : Json());
        m.set("DFFlagDebugPauseVoxelizer", p == 0 ? Json(true) : Json());
        set_many(m, tr("프로필을 적용했습니다"));
    };
    button(pr, tr("성능 (최저 지연)"), [prof] { Loop::get().defer([prof] { prof(0); }); });
    button(pr, tr("균형 (권장)"), [prof] { Loop::get().defer([prof] { prof(1); }); }, Button::Accent);
    button(pr, tr("화질"), [prof] { Loop::get().defer([prof] { prof(2); }); });
    button(pr, tr("공식 허용 목록"), [] { open_url("https://devforum.roblox.com/t/allowlist-for-local-client-configuration-via-fast-flags/3966569"); }, Button::Subtle);

    header(b, tr("렌더링 및 그래픽"));
    int msaa = has("FIntDebugForceMSAASamples") ? (int)f["FIntDebugForceMSAASamples"].i() : 0;
    int mi = msaa == 1 ? 1 : msaa == 2 ? 2 : msaa == 4 ? 3 : 0;
    srow(b, tr("안티앨리어싱 (MSAA)"), tr("1x = 끔. 끄면 GPU 부담과 지연이 줄어듭니다"), "sun",
         dropdown({tr("자동"), tr("1x (끔)"), "2x", "4x"}, mi, [set1](int i) {
             Loop::get().defer([set1, i] { set1("FIntDebugForceMSAASamples", i == 0 ? Json() : Json(std::vector<int>{0, 1, 2, 4}[i])); });
         }));
    int tq = f["DFFlagTextureQualityOverrideEnabled"].type() == Json::Bool && f["DFFlagTextureQualityOverrideEnabled"].b() && has("DFIntTextureQualityOverride")
                 ? (int)f["DFIntTextureQualityOverride"].i() + 1 : 0;
    srow(b, tr("텍스처 품질"), tr("자동 = Roblox가 정함"), "monitor",
         dropdown({tr("자동"), tr("가장 낮음"), tr("낮음"), tr("보통"), tr("높음")}, std::min(4, std::max(0, tq)), [set_many](int i) {
             Loop::get().defer([set_many, i] {
                 Json m = Json::obj();
                 m.set("DFFlagTextureQualityOverrideEnabled", i == 0 ? Json() : Json(true));
                 m.set("DFIntTextureQualityOverride", i == 0 ? Json() : Json(i - 1));
                 set_many(m, "");
             });
         }));
    auto slider_ctl = [&](const char *name, float to, float step, float def, std::function<void(int)> commit_fn, std::function<void()> autofn) {
        auto *r = row(8);
        bool h = has(name);
        auto *s = r->add<Slider>(0, to, h ? (float)f[name].d() : def);
        s->step = step;
        s->fixed_w = 160; s->valign = Align::Center;
        auto *l = txt(r, h ? sk::Json(f[name]).dump() : tr("자동"), 12, Weight::Normal, Tone::Secondary, false);
        l->fixed_w = 34; l->valign = Align::Center;
        s->changed = [l](float v) { l->set_text(std::to_string((int)std::lround(v))); };
        s->released = [commit_fn](float v) { Loop::get().defer([commit_fn, v] { commit_fn((int)std::lround(v)); }); };
        auto *ab = button(r, tr("자동"), [autofn] { Loop::get().defer(autofn); });
        ab->set_visible(h);    // only while a value is set: at auto the label already says "자동" (it showed twice)
        return r;
    };
    srow(b, tr("그래픽 품질 단계 고정"), tr("0~21. 자동이 아니면 게임 안의 그래픽 슬라이더와 시야 거리를 대신합니다"), "monitor",
         slider_ctl("DFIntDebugFRMQualityLevelOverride", 21, 1, 0, [set1](int v) { set1("DFIntDebugFRMQualityLevelOverride", v); },
                    [set1] { set1("DFIntDebugFRMQualityLevelOverride", Json()); }));
    srow(b, tr("회색 하늘"), tr("하늘을 단색 회색으로(별 없음)"), "moon",
         toggle(f["FFlagDebugSkyGray"].type() == Json::Bool && f["FFlagDebugSkyGray"].b(), [set1](bool on) { Loop::get().defer([set1, on] { set1("FFlagDebugSkyGray", on ? Json(true) : Json()); }); }));
    srow(b, tr("복셀 조명 끄기"), tr("조명 계산을 줄여 프레임이 오릅니다(그림자가 단순해짐)"), "sun",
         toggle(f["DFFlagDebugPauseVoxelizer"].type() == Json::Bool && f["DFFlagDebugPauseVoxelizer"].b(), [set1](bool on) { Loop::get().defer([set1, on] { set1("DFFlagDebugPauseVoxelizer", on ? Json(true) : Json()); }); }));
    header(b, tr("엔진"));
    srow(b, tr("풀 거리"), tr("0 = 풀 없음(가장 가벼움). 자동이면 Roblox 기본"), "sun",
         slider_ctl("FIntFRMMaxGrassDistance", 1000, 10, 1000,
                    [set_many](int v) { Json m = Json::obj(); m.set("FIntFRMMaxGrassDistance", v); m.set("FIntFRMMinGrassDistance", 0); set_many(m, ""); },
                    [set_many] { Json m = Json::obj(); m.set("FIntFRMMaxGrassDistance", Json()); m.set("FIntFRMMinGrassDistance", Json()); set_many(m, ""); }));
    srow(b, tr("풀 흔들림 줄이기"), tr("동작 줄이기 계수"), "sun",
         toggle(has("FIntGrassMovementReducedMotionFactor"), [set1](bool on) { Loop::get().defer([set1, on] { set1("FIntGrassMovementReducedMotionFactor", on ? Json(0) : Json()); }); }));
    srow(b, tr("메시 세부 정보 (CSG LOD 거리)"), tr("0~1000 스터드. 낮을수록 먼 곳의 모델을 단순하게 그립니다"), "package",
         slider_ctl("DFIntCSGLevelOfDetailSwitchingDistance", 1000, 10, 1000, [set1](int v) { set1("DFIntCSGLevelOfDetailSwitchingDistance", v); },
                    [set1] { set1("DFIntCSGLevelOfDetailSwitchingDistance", Json()); }));
    b->add<Spacer>(8, 0);
    auto *n = sub(b, tr("FPS 해제, 모션 블러, 프레임 생성, 원격 분석 차단 같은 플래그는 허용 목록에 없어 Roblox가 무시합니다. 렌더러(Vulkan/OpenGL)는 설정 › 렌더링에서 고릅니다."));
}

void App::page_flags(Box *b) {
    const Json &known = st["known"];
    const Json &flags = st["fflags"];
    std::vector<std::string> managed;
    for (auto &x : flags.items()) if (!(x["managed"].type() == Json::Bool && !x["managed"].b())) managed.push_back(x["name"].str());
    auto save = [this](const std::string &n, Json v) {
        Json r = dsb::set_fflag(n, v);
        if (r["ok"].b()) toast(tr("저장했습니다"), "check"); else toast(r["error"].str(tr("저장하지 못했습니다")), "cross");
        load();
    };
    auto del = [this](const std::string &n, bool force) {
        Json r = dsb::del_fflag(n, force);
        if (!r["ok"].b() && !r["manual"].b()) toast(r["error"].str(tr("저장하지 못했습니다")), "cross");
        load();
    };
    auto *h = hrow(b);
    auto *hh = h->add<SectionHeader>(tr("사용 중인 플래그 (") + std::to_string(flags.size()) + ")");
    hh->stretch = 1;
    auto *q = h->add<Field>(tr("플래그 검색"));
    q->glyph = "search";
    q->fixed_w = 200;
    q->valign = Align::Center;
    q->set_text(flag_q);
    q->changed = [this](const std::string &t) { flag_q = t; rebuild(); };
    button(h, tr("가져오기"), [this] {
        portal::ChooserOptions o;
        o.title = tr("FastFlag 가져오기");
        o.filters = {{tr("FastFlag JSON (*.json)"), {"*.json"}}};
        portal::choose_file(o, [this](std::vector<std::string> f) {
            if (f.empty()) return;
            std::string p = portal::uri_to_path(f[0]).empty() ? f[0] : portal::uri_to_path(f[0]);
            Json r = dsb::import_fflags(p);
            if (r["ok"].b()) {
                std::string t = tr("플래그 ") + std::to_string(r["count"].i()) + tr("개를 가져왔습니다");
                if (r["ignored"].i() > 0) t += tr(" · 허용 목록에 없어 뺀 것 ") + std::to_string(r["ignored"].i()) + tr("개");
                if (r["skipped"].i() > 0) t += tr(" · 형식이 맞지 않아 뺀 것 ") + std::to_string(r["skipped"].i()) + tr("개");
                toast(t, "check");
            } else toast(r["error"].str(tr("가져오지 못했습니다")) + (r["ignored"].i() > 0 ? tr(" · 허용 목록에 없어 뺀 것 ") + std::to_string(r["ignored"].i()) + tr("개") : ""), "cross");
            load();
        });
    });
    auto *ex = button(h, tr("내보내기"), [this] {
        portal::ChooserOptions o;
        o.title = tr("FastFlag 내보내기");
        o.save = true;
        o.current_name = "fastflags.json";
        o.filters = {{tr("FastFlag JSON (*.json)"), {"*.json"}}};
        portal::choose_file(o, [this](std::vector<std::string> f) {
            if (f.empty()) return;
            std::string p = portal::uri_to_path(f[0]).empty() ? f[0] : portal::uri_to_path(f[0]);
            if (!sk::ends(sk::lower(p), ".json")) p += ".json";
            Json r = dsb::export_fflags(p);
            toast(r["ok"].b() ? tr("플래그 ") + std::to_string(r["count"].i()) + tr("개를 내보냈습니다") : r["error"].str(tr("완료하지 못했습니다")), r["ok"].b() ? "check" : "cross");
        });
    });
    ex->set_enabled(flags.size() > 0);
    auto *ca = button(h, tr("모두 삭제"), [this, managed, flags_n = flags.size()] {
        std::string t = tr("DelayStrap이 넣은 플래그 ") + std::to_string(managed.size()) + tr("개를 Sober 설정에서 지웁니다. 다시 쓰려면 하나씩 다시 추가해야 합니다.") +
                        (managed.size() < flags_n ? " " + tr("config.json에 직접 넣은 플래그는 그대로 둡니다.") : "");
        Dialog::open(win, tr("플래그 모두 삭제"), t, {tr("취소"), tr("모두 삭제")}, [this, managed](int i) {
            if (i != 1) return;
            Json m = Json::obj();
            for (auto &n : managed) m.set(n, Json());
            dsb::set_fflags(m);
            load();
        }, 1, 0);
    }, Button::Danger);
    ca->set_enabled(!managed.empty());
    if (!flags.size()) sub(b, tr("아직 설정한 플래그가 없습니다."));
    std::string ql = sk::lower(flag_q);
    for (auto &x : flags.items()) {
        std::string name = x["name"].str();
        if (!ql.empty() && !sk::contains(sk::lower(name), ql)) continue;
        bool kn = x["known"].b(), manual = x["managed"].type() == Json::Bool && !x["managed"].b();
        std::string desc;
        if (kn) {
            for (auto &k : known.items()) if (k["name"].str() == name) desc = k["desc"].str();
            if (desc.empty()) desc = tr("Roblox 허용 목록 · Sober에서는 효과 없음");
        } else desc = tr("Roblox 허용 목록에 없어 다음 저장 때 지워집니다");
        if (manual) desc += tr(" · config.json에 직접 넣은 플래그");
        auto *ctl = row(8);
        const Json &v = x["value"];
        if (v.type() == Json::Bool) {
            auto *t = ctl->add<Toggle>(v.b(), [save, name](bool on) { Loop::get().defer([save, name, on] { save(name, on); }); });
            t->valign = Align::Center;
        } else {
            std::string vs = v.is_str() ? v.s() : dsb::pyjson(v);
            auto *f = ctl->add<Field>();
            f->set_text(vs);
            f->fixed_w = 110; f->valign = Align::Center;
            f->finished = [f, vs, save, name] { if (f->text() != vs) Loop::get().defer([save, name, t = f->text()] { save(name, t); }); };
        }
        auto *db = button(ctl, tr("삭제"), [this, name, manual, del] {
            if (manual)
                Dialog::open(win, tr("직접 넣은 플래그 삭제"), name + tr(" 플래그는 DelayStrap이 아니라 config.json에 직접 넣은 것입니다. 그래도 지울까요?"),
                             {tr("취소"), tr("삭제")}, [del, name](int i) { if (i == 1) del(name, true); }, 1, 0);
            else Loop::get().defer([del, name] { del(name, false); });
        });
        db->glyph = "cross";
        auto *r = srow(b, name, desc, kn ? "check" : "cross", ctl);
        (void)r;
    }

    header(b, tr("플래그 추가"));
    auto *card = b->add<Card>();
    card->spacing = 10;
    if (!known.size()) return;
    flag_pick = std::min<int>(flag_pick, (int)known.size() - 1);
    const Json &spec = known[(size_t)flag_pick];
    bool isbool = spec["type"].str() == "bool";
    auto *r = hrow(card);
    std::vector<std::string> names;
    for (auto &k : known.items()) names.push_back(k["name"].str());
    auto *dd = r->add<Dropdown>(names, flag_pick, [this](int i) { Loop::get().defer([this, i] { flag_pick = i; add_val.clear(); rebuild(); }); });
    dd->stretch = 1;
    Field *val = nullptr;
    if (isbool) r->add<Toggle>(add_bool, [this](bool on) { add_bool = on; })->valign = Align::Center;
    else {
        val = r->add<Field>(std::to_string(spec["min"].i()) + "–" + std::to_string(spec["max"].i()));
        val->set_text(add_val);
        val->fixed_w = 110;
        val->changed = [this](const std::string &t) { add_val = t; };
    }
    std::string name = spec["name"].str();
    button(r, tr("추가"), [this, name, isbool, save] {
        if (!isbool && add_val.empty()) return;
        Json v = isbool ? Json(add_bool) : Json(add_val);
        Loop::get().defer([save, name, v] { save(name, v); });
    }, Button::Accent);
    sub(card, spec["desc"].str());
    sub(card, tr("허용 목록: devforum.roblox.com (2025년 9월). Roblox의 서드파티 앱 규칙(2026년 12월 11일)에 따라 목록에 없는 플래그(FPS 해제 등)는 넣을 수 없고, 저장할 때 config.json에서 지워집니다."));
}

void App::page_ext(Box *b) {
    auto link = [b](const std::string &t, const std::string &s, const char *g, std::function<void()> fn) {
        auto *r = srow(b, t, s, g);
        r->chevron = true;
        r->clicked = std::move(fn);
    };
    link("Vinegar (Roblox Studio)", tr("Sober는 Studio를 지원하지 않습니다. VinegarHQ는 Studio에 Vinegar(오픈 소스, Wine)를 안내합니다."), "terminal", [] { open_url("https://vinegarhq.org/Vinegar/"); });
    link("Rojo", tr("Studio와 코드 편집기를 동기화하는 오픈 소스 도구(Studio가 있을 때만 의미가 있습니다)"), "swap", [] { open_url("https://rojo.space/"); });
    link(tr("Roblox API 문서"), tr("Roblox 엔진 API 참고 자료"), "web", [] { open_url("https://create.roblox.com/docs/reference/engine"); });
    link(tr("DelayOS 게임 컨트롤"), tr("게임패드와 키 배치 설정(DelayOS 설정)"), "gamepad", [] { sk::detach({"delay-settings", "keymapping"}); });
    b->add<Spacer>(6, 0);
    sub(b, tr("에셋 교체 도구(Fleasion 등), 유료 VPN(SwiftTunnel), Windows 전용 셰이더(RiShade/ReShade)는 계정 제재 위험이 있거나 Linux에서 동작하지 않아 넣지 않았습니다."));
}

void App::page_manager(Box *b) {
    auto *r = hrow(b, 12);
    auto *c = r->add<Card>();
    c->stretch = 1;
    c->fixed_h = 200;
    c->spacing = 8;
    c->selected = true;
    auto *h = hrow(c, 12);
    app_icon(h, 44);
    auto *tc = h->add<Box>(Box::Column, 2);
    tc->valign = Align::Center;
    txt(tc, "Roblox Player (Sober)", 16, Weight::SemiBold, Tone::Primary, false);
    sub(tc, installed() ? tr("설치됨 · Sober ") + st["version"].str("?") + (st["system"].b() ? tr(" · 시스템 설치") : tr(" · 사용자 설치")) : tr("설치되지 않음"));
    if (!job.empty()) {
        auto *pb = c->add<ProgressBar>();
        pb->indeterminate = frac < 0;
        pb->set_value(std::max(0.0, frac));
        auto *l = sub(c, line); l->wrap = false; l->wrap = false;
    } else if (!update_state.empty())
        sub(c, update_state == "checking" ? tr("업데이트 확인 중…") : update_state == "available" ? tr("업데이트가 있습니다") : tr("최신 버전입니다"));
    c->add<Spacer>(0, 1);
    auto *bs = hrow(c);
    if (!installed()) {
        auto *ib = button(bs, tr("설치"), [this] { Loop::get().defer([this] { wizard = false; open_page("home"); ask_install(); }); }, Button::Accent);
        ib->glyph = "package";
        ib->set_enabled(job.empty());
    } else {
        bool av = update_state == "available";
        auto *ub = button(bs, av ? tr("업데이트") : tr("업데이트 확인"), [this, av] { Loop::get().defer([this, av] { if (av) update_sober(); else check_update(); }); },
                          av ? Button::Accent : Button::Ghost);
        ub->set_enabled(job.empty() && update_state != "checking");
        auto *rp = button(bs, tr("복구"), [this] {
            Dialog::open(win, tr("Sober 복구"), tr("Flathub에서 Sober를 다시 설치합니다. 설정과 로그인 정보, 내려받은 Roblox는 그대로 둡니다."),
                         {tr("취소"), tr("다시 설치")}, [this](int i) { if (i == 1) repair_sober(); }, 1, 0);
        });
        rp->set_enabled(job.empty());
        auto *rm = button(bs, tr("제거"), [this] {
            Dialog::open(win, tr("Sober 제거"), tr("Sober 프로그램을 제거합니다. 로그인 정보와 설정(~/.var/app/org.vinegarhq.Sober)은 남겨 두므로 다시 설치하면 그대로 쓸 수 있습니다."),
                         {tr("취소"), tr("제거")}, [this](int i) { if (i == 1) remove_sober(); }, 1, 0);
        }, Button::Danger);
        rm->set_enabled(job.empty());
    }
    auto *d = r->add<Card>();
    d->fixed_w = 260; d->fixed_h = 200;
    d->spacing = 6;
    txt(d, tr("저장 공간"), 13, Weight::SemiBold, Tone::Primary, false);
    for (auto &[t, k] : std::vector<std::pair<std::string, const char *>>{{tr("Roblox 앱과 로그인"), "data"}, {tr("캐시"), "cache"}, {tr("설정"), "config"}, {tr("모드"), "overlay"}}) {
        auto *rr = hrow(d);
        sub(rr, t)->stretch = 1;
        sub(rr, disk.is_obj() ? mb((double)disk[k].i()) : "…")->wrap = false;
    }
    d->add<Spacer>(0, 1);
    std::string var = disk.is_obj() ? disk["var"].str() : dsb::var_dir();
    button(d, tr("폴더 열기"), [var] { open_url("file://" + var); })->halign = Align::Start;
    b->add<Spacer>(6, 0);
    sub(b, tr("Sober는 Flathub에서 업데이트되고, Roblox 앱(APK)은 Sober가 필요한 버전을 직접 내려받습니다. 배포 채널 선택은 Sober가 지원하지 않습니다."));
}

void App::page_sober(Box *b) {
    const Json &c = st["cfg"];
    std::string preset = opt("preset").empty() ? "latency" : opt("preset");
    const Json &mh = st["mangohud"];
    if (!st["cfgError"].str().empty()) note(b, st["cfgError"].s(), Color::rgb(0xFF6B6B));
    header(b, tr("프리셋"));
    // two rows of two: four cards in one row left ~150 px of text each, so titles and descriptions were cut
    EqualRow *rows[2] = {nullptr, nullptr};
    int ci = 0;
    for (auto &[id, t, d] : std::vector<std::tuple<std::string, std::string, std::string>>{
             {"latency", tr("저지연 (권장)"), tr("Vulkan, 성능 우선 그래픽, 안티앨리어싱·풀 끔, 수직 동기화 끔, GameMode")},
             {"balanced", tr("균형"), tr("Vulkan, Sober 기본 그래픽, 수직 동기화 끔")},
             {"quality", tr("고화질"), tr("Vulkan, 품질 우선 그래픽, MSAA 4x, 수직 동기화 켬")},
             {"potato", tr("저사양"), tr("약한 PC용: 최저 그래픽 단계, 작은 텍스처, 풀·복셀 조명 끔, 메모리 제한")}}) {
        EqualRow *&pr = rows[ci / 2]; ci++;
        if (!pr) pr = b->add<EqualRow>(8.f);
        auto *card = pr->add<Card>();
        card->stretch = 1;
        card->fixed_h = 84;
        card->padding(12, 14);
        card->spacing = 4;
        card->clickable = card->hoverable = true;
        card->selected = preset == id;
        auto *hr = hrow(card, 6);
        auto *tl = txt(hr, t, 13, Weight::SemiBold, Tone::Primary, false); tl->stretch = 1;
        if (preset == id) { auto *ic = hr->add<Icon>("check", 14); ic->color = theme::get().accent; ic->valign = Align::Center; }
        auto *s = sub(card, d); s->max_lines = 3;
        std::string pid = id;
        card->clicked = [this, pid] {
            Loop::get().defer([this, pid] {
                Json r = dsb::apply_preset(pid, false);
                if (r["ok"].b()) toast(tr("프리셋을 적용했습니다"), "check"); else toast(r["error"].str(tr("적용하지 못했습니다")), "cross");
                load();
            });
        };
    }
    header(b, tr("렌더링"));
    srow(b, tr("렌더러"), tr("Vulkan이 지연이 가장 적습니다. 화면이 깨지거나 시작하지 않으면 OpenGL(레거시 렌더링)을 쓰세요."), "monitor",
         dropdown({"Vulkan", tr("OpenGL (레거시)")}, c["use_opengl"].b() ? 1 : 0, [](int i) { Loop::get().defer([i] { set_key("use_opengl", i == 1); }); }, 160));
    std::vector<std::string> gv = {"performance", "balanced", "quality"};
    int gi = int(std::find(gv.begin(), gv.end(), c["graphics_optimization_mode"].str("balanced")) - gv.begin());
    srow(b, tr("그래픽 최적화"), tr("성능 = 프레임 우선, 품질 = 화질 우선"), "sun",
         dropdown({tr("성능"), tr("균형"), tr("품질")}, gi < 3 ? gi : 1, [gv](int i) { Loop::get().defer([gv, i] { set_key("graphics_optimization_mode", gv[i]); }); }, 160));   // Q12: as wide as the Renderer one
    srow(b, "GameMode", tr("게임 중 DelayOS 게임 모드: 성능 전원, 게임용 스케줄러, X3D V-Cache 코어 우선"), "gamepad", key_toggle("enable_gamemode"));
    srow(b, "HiDPI", tr("고해상도 화면에서 선명하게(Wayland 전용)"), "monitor", key_toggle("enable_hidpi"));
    auto *fb = row(8);
    button(fb, tr("Roblox 설정 · FPS"), [this] { Loop::get().defer([this] { go("roblox"); }); });
    button(fb, tr("실행 옵션"), [this] { Loop::get().defer([this] { go("deploy"); }); });
    srow(b, tr("FPS 제한 / 해제"), tr("Roblox 설정 파일(GlobalBasicSettings_13.xml)의 최대 프레임 속도를 원하는 값으로 바꾸거나 제한을 풉니다. 수직 동기화는 실행 옵션에서 끕니다."), "sun", fb);

    header(b, tr("실행 방식"));
    bool avail = mh["available"].b();
    std::string ms = avail ? tr("게임 화면에 FPS·프레임 시간·CPU/GPU 사용량을 보여 줍니다. Vulkan 렌더러에서만 보이고, 다음에 Roblox를 시작할 때 적용됩니다.")
                           : mh["reason"].str(tr("지금은 쓸 수 없습니다")) + (mh["ext"].str().empty() ? "" : " " + tr("[설치]를 누르면 Flathub에서 받습니다(인터넷 필요)."));
    Widget *mc = nullptr;
    if (avail) mc = toggle(opt("mangohud") == "1", [](bool on) { Loop::get().defer([on] { set_opt_sw("mangohud", on); }); });
    else if (!mh["ext"].str().empty()) {
        auto *ib = new Button(mh_busy ? tr("설치") + "…" : tr("설치"), [this] {
            if (mh_busy) return;
            mh_busy = true;
            rebuild();
            auto *r = new Json;
            sk::work::run([r] { *r = dsb::mangohud_install(); }, [this, r] {
                mh_busy = false;
                toast((*r)["ok"].b() ? (*r)["text"].str(tr("MangoHud 확장을 설치했습니다")) : (*r)["error"].str(tr("설치하지 못했습니다")), (*r)["ok"].b() ? "check" : "cross");
                delete r;
                load();
            });
        });
        ib->valign = Align::Center;
        ib->set_enabled(!mh_busy);
        mc = ib;
    }
    srow(b, tr("MangoHud 오버레이"), ms, "monitor", mc);
    srow(b, tr("XWayland로 실행"), tr("Wayland 대신 X11(XWayland)로 Roblox를 엽니다. 화면이 뜨지 않거나 창·마우스가 이상할 때 켜 보세요. HiDPI는 Wayland에서만 동작합니다."), "monitor",
         toggle(opt("xwayland") == "1", [](bool on) { Loop::get().defer([on] { set_opt_sw("xwayland", on); }); }));

    header(b, tr("게임"));
    srow(b, tr("서버 위치 표시"), tr("게임에 들어갈 때 접속한 서버의 위치를 보여 줍니다"), "web", key_toggle("server_location_indicator_enabled"));
    srow(b, tr("게임을 나가면 닫기"), tr("게임에서 나가면 Sober를 종료합니다"), "power", key_toggle("close_on_leave"));
    srow(b, tr("게임패드 권한"), tr("게임에 게임패드 사용을 허용합니다"), "gamepad", key_toggle("allow_gamepad_permission"));
    srow(b, tr("콘솔 화면"), tr("게임패드에 맞춘 콘솔용 Roblox 화면을 씁니다"), "monitor", key_toggle("use_console_experience"));
    srow(b, tr("모바일 홈 화면"), tr("Roblox 앱의 모바일 홈 화면을 씁니다"), "apk", key_toggle("enable_mobile_home_screen"));
    std::vector<std::string> tv = {"off", "on", "fake-off"};
    int ti = int(std::find(tv.begin(), tv.end(), c["touch_mode"].str("off")) - tv.begin());
    srow(b, tr("터치 모드"), tr("터치스크린용 조작"), "cursor",
         dropdown({tr("끔"), tr("켬"), tr("숨김(fake-off)")}, ti < 3 ? ti : 0, [tv](int i) { Loop::get().defer([tv, i] { set_key("touch_mode", tv[i]); }); }));

    header(b, tr("Discord 및 계정"));
    srow(b, tr("Discord 상태 표시"), tr("Discord에 지금 하는 게임을 보여 줍니다"), "web", key_toggle("discord_rpc_enabled"));
    srow(b, tr("Discord 참가 버튼"), tr("친구가 Discord에서 바로 참가할 수 있게 합니다"), "web", key_toggle("discord_rpc_show_join_button"))->set_enabled(c["discord_rpc_enabled"].b());
    srow(b, tr("로그인 정보를 KDE 지갑에 저장 (실험적)"), tr("libsecret으로 Roblox 로그인 정보를 보관합니다"), "shield", key_toggle("use_libsecret"));

    header(b, tr("설정 파일"));
    auto *rb = new Button(tr("되돌리기"), [this] { Loop::get().defer([this] { toast_r(dsb::restore_backup(), tr("되돌렸습니다"), tr("완료하지 못했습니다")); load(); }); });
    rb->valign = Align::Center;
    srow(b, tr("백업에서 되돌리기"), tr("마지막으로 바꾸기 전의 config.json으로 돌아갑니다"), "swap", rb)->set_enabled(st["hasBackup"].b());
    auto *xb = new Button(tr("초기화"), [this] {
        Dialog::open(win, tr("Sober 설정 초기화"), tr("Sober가 다음에 시작할 때 기본 설정 파일을 새로 만듭니다. 지금 설정은 백업으로 남습니다."),
                     {tr("취소"), tr("초기화")}, [this](int i) {
                         if (i != 1) return;
                         Json r = dsb::reset_config();
                         toast(r["ok"].b() ? tr("초기화했습니다") : tr("완료하지 못했습니다"), r["ok"].b() ? "check" : "cross");
                         load();
                     }, 1, 0);
    });
    xb->variant = Button::Danger; xb->valign = Align::Center;
    srow(b, tr("설정 초기화"), tr("Sober 기본값으로 되돌립니다. 지금 파일은 config.json.delayos-bak으로 남습니다."), "cross", xb);
    std::string cp = st["cfgPath"].str();
    auto *ob = new Button(tr("폴더 열기"), [cp] { open_url("file://" + dir_of(cp)); });
    ob->valign = Align::Center;
    srow(b, tr("설정 파일 위치"), cp, "hdd", ob);

    header(b, "DelayStrap");
    srow(b, tr("알림"), tr("Sober 설치·업데이트가 끝나면(창이 뒤에 있을 때), 그리고 Roblox가 시작하지 못하면 알림을 보냅니다"), "speaker",
         toggle(opt("notify") != "0", [](bool on) { Loop::get().defer([on] { dsb::set_opt("notify", on ? "1" : "0"); A.load(); }); }));
    auto *pb = row(8);
    button(pb, tr("내보내기"), [this] {
        portal::ChooserOptions o;
        o.title = tr("설정 내보내기");
        o.save = true;
        o.current_name = "delaystrap.json";
        o.filters = {{tr("DelayStrap 설정 (*.json)"), {"*.json"}}};
        portal::choose_file(o, [this](std::vector<std::string> f) {
            if (f.empty()) return;
            std::string p = portal::uri_to_path(f[0]).empty() ? f[0] : portal::uri_to_path(f[0]);
            if (!sk::ends(sk::lower(p), ".json")) p += ".json";
            Json r = dsb::export_profile(p);
            toast(r["ok"].b() ? tr("내보냈습니다") : tr("완료하지 못했습니다"), r["ok"].b() ? "check" : "cross");
        });
    });
    button(pb, tr("가져오기"), [this] {
        portal::ChooserOptions o;
        o.title = tr("설정 가져오기");
        o.filters = {{tr("DelayStrap 설정 (*.json)"), {"*.json"}}};
        portal::choose_file(o, [this](std::vector<std::string> f) {
            if (f.empty()) return;
            std::string p = portal::uri_to_path(f[0]).empty() ? f[0] : portal::uri_to_path(f[0]);
            Json r = dsb::import_profile(p);
            long n = r["ok"].b() ? (long)r["skippedCommands"].i() : 0;
            toast(r["ok"].b() ? (n > 0 ? tr("가져왔습니다. 함께 실행할 프로그램 ") + std::to_string(n) + tr("개는 안전을 위해 가져오지 않았습니다.") : tr("가져왔습니다"))
                              : r["error"].str(tr("가져오지 못했습니다")), r["ok"].b() ? "check" : "cross");
            ui = dsb::ui_get();
            apply_theme();
            load();
        });
    });
    srow(b, tr("설정 프로필"), tr("DelayStrap과 Sober 설정 전체를 파일로 내보내거나 가져옵니다"), "swap", pb);
    auto *ws = srow(b, tr("처음 설정 다시 하기"), "", "swap");
    ws->chevron = true;
    ws->clicked = [this] { Loop::get().defer([this] { set_ui("setupDone", false); wizard = true; rebuild(); }); };
}

void App::page_shortcuts(Box *b) {
    auto set_desk = [this](const std::string &id, bool on, const std::string &name, const std::string &icon) {
        if (!dsb::set_desktop(id, on, name, icon)["ok"].b()) toast(tr("만들지 못했습니다"), "cross");
        sc = dsb::shortcuts();
        rebuild();
    };
    header(b, tr("일반"));
    auto *g = hrow(b);
    auto *r1 = g->add<SettingsRow>(tr("바탕화면 아이콘"), "", "");
    r1->stretch = 1;
    r1->set_control(toggle(sc["main"]["desktop"].b(), [this, set_desk](bool on) {
        Loop::get().defer([this, set_desk, on] { set_desk("main", on, sc["main"]["name"].str(), sc["main"]["icon"].str()); });
    }));
    auto *r2 = g->add<SettingsRow>(tr("시작 메뉴 아이콘"), "", "");
    r2->stretch = 1;
    r2->set_control(toggle(sc.is_obj() ? sc["startMenu"].b() : true, [this](bool on) { Loop::get().defer([this, on] { dsb::set_start_menu(on); sc = dsb::shortcuts(); rebuild(); }); }));
    if (sc.is_obj() && sc["installed"].type() == Json::Bool && !sc["installed"].b()) {     // binary run without the package
        for (auto *r : {r1, r2}) { r->set_subtitle_lines(2); r->set_subtitle(tr("Store에서 DelayStrap을 설치하면 쓸 수 있습니다")); r->set_enabled(false); }
    }

    header(b, tr("기능 바로 가기"));
    sub(b, tr("바탕화면에 만들어집니다. Roblox Studio는 Sober가 지원하지 않아 없습니다."));
    auto *grid = hrow(b);
    for (auto &[id, t] : std::vector<std::pair<std::string, std::string>>{{"play", tr("Roblox 실행")}, {"settings", tr("런처 설정")}}) {
        const Json &s = sc[id];
        auto *colm = grid->add<Box>(Box::Column, 0);
        colm->stretch = 1;
        colm->valign = Align::Start;
        auto *hr = colm->add<SettingsRow>(t, s["desktop"].b() ? tr("바탕화면: ") + s["name"].str() : tr("없음"), "");
        hr->expandable = true;
        hr->expanded = expanded.count(id) > 0;
        std::string sid = id;
        hr->clicked = [this, sid] { Loop::get().defer([this, sid] { if (expanded.count(sid)) expanded.erase(sid); else expanded.insert(sid); rebuild(); }); };
        auto *nmf = new Field();
        auto *icf = new Field();
        nmf->set_text(s["name"].str());
        icf->set_text(s["icon"].str());
        hr->set_control(toggle(s["desktop"].b(), [set_desk, sid, nmf, icf](bool on) {
            Loop::get().defer([set_desk, sid, on, n = nmf->text(), i = icf->text()] { set_desk(sid, on, n, i); });
        }));
        auto *body = colm->add<Box>(Box::Column, 8);
        body->padding(12, 16);
        body->set_visible(expanded.count(id) > 0);
        sub(body, tr("이름"));
        body->adopt(nmf);
        nmf->submitted = [set_desk, sid, nmf, icf] { Loop::get().defer([set_desk, sid, n = nmf->text(), i = icf->text()] { set_desk(sid, true, n, i); }); };
        sub(body, tr("아이콘 (테마 아이콘 이름 또는 이미지 파일)"));
        auto *ir = hrow(body);
        std::string icn = s["icon"].str();
        app_icon(ir, 28, icn.empty() ? "delayos-delaystrap" : icn);
        ir->adopt(icf);
        icf->stretch = 1;
        button(ir, tr("찾기"), [icf] {
            portal::ChooserOptions o;
            o.title = tr("아이콘 이미지");
            o.filters = {{tr("이미지 (*.png *.svg *.jpg)"), {"*.png", "*.svg", "*.jpg"}}};
            portal::choose_file(o, [icf](std::vector<std::string> f) { if (!f.empty()) icf->set_text(portal::uri_to_path(f[0]).empty() ? f[0] : portal::uri_to_path(f[0])); });
        });
        button(body, tr("적용"), [set_desk, sid, nmf, icf] { Loop::get().defer([set_desk, sid, n = nmf->text(), i = icf->text()] { set_desk(sid, true, n, i); }); }, Button::Accent)->halign = Align::Start;
    }

    header(b, tr("게임 바로 가기"));
    auto *card = b->add<Card>();
    card->spacing = 10;
    auto *seg = card->add<Segmented>(std::vector<Segmented::Item>{{tr("게임"), ""}, {tr("비공개 서버"), ""}, {tr("서버 인스턴스"), ""}}, gkind,
                                     [this](int i) { gkind = i; rebuild(); });
    seg->halign = Align::Start;
    auto field_row = [card](const std::string &label, std::string *val, const std::string &ph) {
        auto *r = hrow(card, 10);
        auto *l = txt(r, label, 12, Weight::Normal, Tone::Secondary, false);
        l->fixed_w = 110; l->valign = Align::Center;
        auto *f = r->add<Field>(ph);
        f->stretch = 1;
        f->set_text(*val);
        f->changed = [val](const std::string &t) { *val = t; };
    };
    field_row(tr("이름"), &gname, tr("예: 내 최애 게임"));
    if (gkind != 1) field_row("Place ID", &gplace, tr("게임 주소의 숫자 (roblox.com/games/123456…)"));
    if (gkind == 1) field_row(tr("링크 또는 코드"), &gcode, "https://www.roblox.com/share?code=…&type=Server");
    if (gkind == 2) field_row(tr("서버 ID"), &ginst, "gameInstanceId");
    auto add_game = [this](bool desk) {
        std::string p = gplace;
        auto gi = p.find("/games/");
        if (gi != std::string::npos) { std::string t; for (size_t i = gi + 7; i < p.size() && isdigit((unsigned char)p[i]); i++) t += p[i]; if (!t.empty()) p = t; }
        std::string digits;
        for (char ch : p) if (isdigit((unsigned char)ch)) digits += ch;
        static const char *K[] = {"game", "private", "instance"};
        Json r = dsb::add_game(gname, digits, K[gkind], gcode, ginst);
        if (!r["ok"].b()) { toast(r["error"].str(tr("확인하세요")), "cross"); return; }
        if (desk) {
            std::string nm = r["name"].str();
            if (nm.empty()) nm = gname.empty() ? tr("Roblox 게임") : gname;
            Json d = dsb::game_desktop(r["uri"].str(), nm);
            toast(d["ok"].b() ? tr("바탕화면에 만들었습니다") : tr("만들지 못했습니다"), d["ok"].b() ? "check" : "cross");
        } else play(r["uri"].str());
    };
    auto *br = hrow(card);
    button(br, tr("게임 실행"), [add_game] { Loop::get().defer([add_game] { add_game(false); }); }, Button::Accent);
    button(br, tr("바탕화면 바로 가기 만들기"), [add_game] { Loop::get().defer([add_game] { add_game(true); }); });
}

void App::page_news(Box *b) {
    if (news.items().empty()) { sub(b, tr("아직 소식이 없습니다")); return; }
    for (auto &n : news.items()) {
        if (!n.is_obj()) continue;
        auto *c = b->add<Card>();
        c->spacing = 6;
        auto *h = hrow(c);
        txt(h, n["title"].str(), 14, Weight::SemiBold, Tone::Primary, false)->valign = Align::Center;
        auto *vb = h->add<Box>(Box::Row);
        vb->bg = theme::get().accentSoft(); vb->radius = 10; vb->padding(2, 6); vb->valign = Align::Center;
        txt(vb, n["version"].is_str() ? n["version"].s() : dsb::pyjson(n["version"]), 11, Weight::Normal, Tone::Accent, false);
        sub(h, n["date"].str())->valign = Align::Center;
        for (auto &it : n["items"].items()) sub(c, "• " + it.str())->set_size(13);
    }
}

void App::page_about(Box *b) {
    auto *c = b->add<Card>();
    c->spacing = 10;
    txt(c, tr("DelayStrap은 DelayOS가 직접 만든 Roblox 실행기입니다(GPL-3.0, DelayOS 저장소). Roblox를 실행하는 부분은 VinegarHQ의 Sober이며, 사용자가 Flathub에서 직접 설치합니다. DelayOS는 Sober를 포함하거나 다시 배포하지 않습니다."));
    sub(c, tr("Sober: 무료, 소스 비공개(독점) 소프트웨어. 개인 PC에서 Roblox를 실행하는 용도로만 사용이 허락됩니다. Roblox 및 Roblox 로고는 Roblox Corporation의 상표이며, DelayStrap과 Sober는 Roblox와 관계가 없습니다. DelayStrap 아이콘은 DelayOS가 직접 그렸습니다. DelayStrap은 Bloxstrap/Voidstrap에서 구성 아이디어만 참고했고 코드는 새로 작성했습니다."));
    auto *f = hrow(c);
    for (auto &[t, u] : std::vector<std::pair<std::string, std::string>>{{tr("Sober 홈페이지"), "https://sober.vinegarhq.org/"},
                                                                         {tr("Sober 이용 약관"), "https://sober.vinegarhq.org/notice.txt"},
                                                                         {tr("Sober 설정 문서"), "https://vinegarhq.org/Sober/Configuration/"},
                                                                         {"Flathub", "https://flathub.org/apps/org.vinegarhq.Sober"}})
        button(f, t, [u = u] { open_url(u); }, Button::Subtle);
    header(b, tr("Sober로 할 수 없는 것"));
    sub(b, tr("Roblox Studio(VinegarHQ는 Vinegar를 안내합니다), 여러 개 동시 실행(Roblox가 금지), 배포 채널 선택, FPS 해제 Fast Flag(Roblox 허용 목록에 없음). Windows용 Roblox는 Hyperion 안티치트 때문에 Wine으로 실행되지 않습니다."));
    auto *h = hrow(b);
    h->add<SectionHeader>(tr("없앤 기능"))->stretch = 1;
    button(h, tr("Roblox 공지 보기"), [] { open_url("https://devforum.roblox.com/t/a-reminder-about-third-party-apps-launchers-and-extensions/5027773"); }, Button::Subtle);
    sub(b, tr("Roblox가 2026년 12월 11일 서드파티 앱 규칙을 다시 알렸습니다. 앱의 에셋(커서, 글꼴 등)을 바꾸는 것은 허용되지 않고, 로컬 설정은 허용 목록의 성능 설정만 허용됩니다. 그래서 DelayStrap 1.1에서 모드(커서, 사망 효과음)를 없앴고, FastFlag는 허용 목록의 것만 씁니다. DelayStrap이 넣었던 모드 파일은 한 번 지웠고, 직접 넣은 다른 파일은 그대로 둡니다."));
}

} // namespace

int main(int argc, char **argv) {
    std::vector<std::string> args(argv + 1, argv + argc);
    if (sk::instance::forward(APP_ID, args)) return 0;
    if (!app::init(argc, argv, nullptr)) return 1;
    theme::app_mode = true;
    A.ui = dsb::ui_get();
    A.tier = dsb::tier();
    A.st = dsb::status();
    bool has_settings = std::find(args.begin(), args.end(), "--settings") != args.end();
    bool has_install = std::find(args.begin(), args.end(), "--install") != args.end();
    A.wizard = !A.ui["setupDone"].b() && !has_settings && !has_install;
    A.page = has_settings ? "sober" : "home";
    A.apply_theme();
    theme::changed.connect([] {     // the system scheme flipped: a fixed 어둡게 / 밝게 stays
        std::string m = A.ui["theme"].str("system");
        if ((m == "dark" || m == "light") && theme::get().dark != (m == "dark")) {
            const_cast<theme::T &>(theme::get()).dark = (m == "dark");
            theme::changed.emit();
        }
    });

    A.installer = std::make_unique<ds::store::Installer>(
        [](const std::string &k, double f, const std::string &t) { sk::work::run([] {}, [k, f, t] { A.installer_progress(k, f, t); }); },
        [](const std::string &k, bool ok, const std::string &m) { sk::work::run([] {}, [k, ok, m] { A.installer_finished(k, ok, m); }); },
        [] {});

    auto *w = new Window("DelayStrap", APP_ID, 980, 680);
    A.win = w;
    w->set_min_size(760, 520);
    A.apply_zoom();
    auto *bd = new Backdrop;
    A.bd = bd;
    bd->want_bg = [] {
        return !A.low_end() && !A.ui["bg"].str().empty() && (A.ui["bgEverywhere"].b() || A.wizard || A.page == "home");
    };
    bd->want_snow = [] { return !A.low_end() && A.ui["snow"].b(); };
    bd->want_glow = [] { return !A.low_end() && A.ui["glow"].b(); };
    bd->bg_path = [] { return A.ui["bg"].str(); };
    bd->bg_opacity = [] { return (float)A.ui["bgOpacity"].d(1); };
    bd->bg_dim = [] { return (float)A.ui["bgDim"].d(0); };

    auto *layers = bd->add<Box>(Box::Column);
    A.wizard_box = layers->add<Box>(Box::Column);
    A.wizard_box->stretch = 1;
    A.main_box = layers->add<Box>(Box::Row);
    A.main_box->stretch = 1;
    A.sidebar = A.main_box->add<Box>(Box::Column, 1);
    A.sidebar->fixed_w = 232;
    A.sidebar->padding(12);
    auto *content = A.main_box->add<Box>(Box::Column);
    content->stretch = 1;
    auto *top = content->add<Box>(Box::Row, 6);
    top->pad[0] = 10; top->pad[1] = 20; top->pad[3] = 20;
    top->fixed_h = 44;
    A.b_back = top->add<IconButton>("arrow-left", [] { Loop::get().defer([] { A.go_back(); }); });
    A.b_fwd = top->add<IconButton>("arrow-right", [] { Loop::get().defer([] { A.go_fwd(); }); });
    A.top_title = txt(top, "", 12, Weight::Normal, Tone::Secondary, false);
    A.top_title->valign = Align::Center;
    top->add<Spacer>(0, 1);
    A.search = top->add<Field>(tr("설정 검색"));
    A.search->glyph = "search";
    A.search->radius = -1;
    A.search->fixed_w = 240;
    A.search->valign = Align::Center;
    A.search->changed = [](const std::string &t) { A.query = sk::strip(t); A.rebuild(); };
    A.search->submitted = [] {
        std::string q = sk::lower(A.query);
        if (q.empty()) return;
        for (auto &[words, id] : INDEX)
            if (sk::contains(sk::lower(tr(words)), q)) {
                std::string pid = id;
                Loop::get().defer([pid] { A.query.clear(); A.search->set_text(""); A.go(pid); });
                return;
            }
    };
    auto *ver = top->add<Box>(Box::Row);
    ver->bg = theme::get().accentSoft();
    ver->radius = 11;
    ver->padding(3, 8);
    ver->valign = Align::Center;
    txt(ver, std::string("v") + VERSION, 11, Weight::Normal, Tone::Accent, false);
    A.scroll = content->add<Scroll>();
    A.scroll->stretch = 1;

    w->set_root(bd);
    w->toast_area = {};
    w->on_key = [](const KeyEvent &e) {
        if (!e.pressed) return false;
        if (e.sym == XKB_KEY_Escape && !A.query.empty()) { A.query.clear(); A.search->set_text(""); A.rebuild(); return true; }
        return false;
    };
    w->on_active_changed = [](bool on) {
        if (!on) return;
        A.bd->tick();
        if (A.page == "home" && !A.wizard) { A.enter_page(); A.rebuild(); }   // back from the game: the recent list is read again
    };

    A.handle_args(args);
    A.enter_page();
    A.build();
    w->show();
    sk::instance::listen(APP_ID, [](std::vector<std::string> a, std::string token) {
        A.handle_args(a);
        A.win->activate(token);
        if (A.setup_wanted) { A.setup_wanted = false; A.play(A.pending_uri); A.rebuild(); return; }
        if (!A.pending_uri.empty() && A.installed() && !A.play_after_install) A.play(A.pending_uri);
        A.rebuild();
    });
    if (A.setup_wanted) Loop::get().defer([] { A.setup_wanted = false; A.play(A.pending_uri); });
    int rc = app::run();
    sk::instance::release();
    return rc;
}
