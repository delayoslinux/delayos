// 하는 일: 접근성 페이지예요. 텍스트 크기(디스플레이로 가기), 포인터 크기, 애니메이션, 돋보기, 색 반전·필터, 시각적 경고음, 고정 키 같은 키보드 도움.
// 부르는 곳: app.cpp 가 registry id "accessibility" 로 만들어요 (Win+U). 뒷단: sb/access.cpp, sb/appearance.cpp (set_motion).
// Port of qml/pages/Accessibility.qml.
#include "../s5util.h"
#include <algorithm>

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace s5;

class AccessibilityPage : public Page {
public:
    struct T { Toggle *t; const char *field; bool def; };
    std::vector<T> toggles;
    Dropdown *cur_dd = nullptr, *mode_dd = nullptr;
    SettingsRow *mode_row = nullptr, *reader_row = nullptr;
    Button *reader_btn = nullptr;
    std::vector<int> sizes;
    static constexpr int FMODES[3] = {1, 0, 2};   // KWin colorblindnesscorrection Mode: 0 protanopia, 1 deuteranopia, 2 tritanopia

    void build(Box *b) override {
        b->add<SectionHeader>(tr("시각"));
        auto *txt = row(b, tr("텍스트 크기"), tr("디스플레이 배율로 텍스트와 앱의 크기를 바꿉니다"), "g:font");
        txt->chevron = true;
        txt->clicked = [this] { ctx->navigate("display", "d-scale"); };
        key(txt, "ac-text");

        SettingsRow *r = nullptr;
        sizes = {24, 32, 48, 64, 96};
        cur_dd = dropdown_row(b, tr("마우스 포인터 크기"), tr("일부 앱은 다시 로그인한 뒤에 바뀝니다"), "g:cursor", size_labels(), 0,
                              [this](int i) { apply("access.set_cursor_size", Json::arr({sizes[i]})); }, 0, &r);
        key(r, "ac-cursor");

        // the same setting as 개인 설정 › 애니메이션 효과 (끔 / 켬)
        tog(b, "ac-motion", "motion", true, tr("애니메이션 효과"), tr("끄면 창과 메뉴가 움직임 없이 바로 나타납니다"), "preferences-desktop-effects",
            [this](bool on) { apply("appearance.set_motion", Json::arr({on ? "on" : "off"})); });
        tog(b, "ac-zoom", "zoom", true, tr("돋보기"), tr("Win + = 키로 확대, Win + - 키로 축소, Win + Esc 키로 끝냅니다"), "zoom-in",
            [this](bool on) { apply("access.set_effect", Json::arr({"zoom", on})); });
        tog(b, "ac-invert", "invert", false, tr("색 반전"), tr("화면의 색을 반대로 바꿉니다. Win + Ctrl + I 키로 잠깐 켜고 끌 수도 있습니다"), "g:contrast",
            [this](bool on) { apply("access.set_effect", Json::arr({"invert", on})); });
        tog(b, "ac-filter", "filter", false, tr("색 필터"), tr("색을 구별하기 쉽게 화면의 색을 조정합니다"), "g:sun",
            [this](bool on) { apply("access.set_effect", Json::arr({"colorblindnesscorrection", on})); });
        mode_dd = dropdown_row(b, tr("필터 종류"), "", "",
                               {tr("적록(녹색 약함, 녹색약)"), tr("적록(적색 약함, 적색약)"), tr("청황(청색약)")}, 0,
                               [this](int i) { apply("access.set_filter_mode", Json::arr({FMODES[i]})); }, 220, &mode_row);
        key(mode_row, "ac-filtermode");
        mode_row->set_enabled(false);

        reader_row = row(b, tr("화면 읽기 프로그램"), tr("DelayOS에는 화면 읽기 프로그램이 들어 있지 않습니다"), "audio-volume-high");
        key(reader_row, "ac-reader");
        reader_btn = new Button(tr("시작"));
        reader_btn->clicked = [] { sk::detach({"orca"}); };
        reader_btn->set_visible(false);
        reader_row->set_control(reader_btn);

        b->add<SectionHeader>(tr("청각"));
        tog(b, "ac-bell", "bell", false, tr("시각적 경고음"), tr("경고음이 울릴 때 화면을 깜박입니다"), "preferences-desktop-notification-bell",
            [this](bool on) { apply("access.set_key", Json::arr({"bell", on})); });

        b->add<SectionHeader>(tr("키보드"));
        auto kb = [&](const char *k, const char *f, const std::string &t, const std::string &s) {
            std::string kk = f;
            tog(b, k, f, false, t, s, "input-keyboard", [this, kk](bool on) { apply("access.set_key", Json::arr({kk, on})); });
        };
        kb("ac-sticky", "sticky", tr("고정 키"), tr("Shift, Ctrl, Alt, Win 키를 한 번에 하나씩 눌러 바로 가기 키를 씁니다"));
        kb("ac-gestures", "gestures", tr("바로 가기 키로 켜기"), tr("Shift 키를 다섯 번 누르면 고정 키, 8초 동안 누르고 있으면 필터 키가 켜집니다"));
        kb("ac-slow", "slow", tr("필터 키: 짧게 누른 키 무시"), tr("키를 잠깐 눌러서는 입력되지 않고 조금 누르고 있어야 입력됩니다"));
        kb("ac-bounce", "bounce", tr("필터 키: 반복 입력 무시"), tr("같은 키를 빠르게 여러 번 누르면 한 번만 입력됩니다"));
        kb("ac-toggle", "toggle", tr("토글 키"), tr("Caps Lock, Num Lock, Scroll Lock 키를 누르면 소리를 냅니다"));
    }

    void tog(Box *b, const char *k, const char *field, bool def, const std::string &title, const std::string &sub,
             const std::string &icon, std::function<void(bool)> on_change) {
        SettingsRow *r = nullptr;
        Toggle *t = toggle_row(b, title, sub, icon, [on_change](Toggle *, bool on) { on_change(on); }, &r);
        key(r, k);
        toggles.push_back({t, field, def});
    }

    std::vector<std::string> size_labels() {
        std::vector<std::string> o;
        for (int v : sizes) {
            const char *n = v == 24 ? "보통" : v == 32 ? "크게" : v == 48 ? "더 크게" : v == 64 ? "아주 크게" : v == 96 ? "가장 크게" : nullptr;
            o.push_back(n ? tr(n) + " (" + std::to_string(v) + ")" : std::to_string(v));
        }
        return o;
    }

    void shown() override { load(); }

    void load() {
        ctx->call("access.state", Json::arr(), guard([this](const Json &r) {
            if (r.has("error")) return;
            for (auto &t : toggles) t.t->set_checked(r.has(t.field) ? r[t.field].b() : t.def, false);
            int cur = int(r["cursor"].i(24));
            sizes = {24, 32, 48, 64, 96};
            if (std::find(sizes.begin(), sizes.end(), cur) == sizes.end()) { sizes.push_back(cur); std::sort(sizes.begin(), sizes.end()); }
            cur_dd->set_items(size_labels());
            cur_dd->set_current(int(std::find(sizes.begin(), sizes.end(), cur) - sizes.begin()));
            mode_row->set_enabled(r["filter"].b());
            int fm = int(r["filterMode"].i(0));
            mode_dd->set_current(int(std::find(std::begin(FMODES), std::end(FMODES), fm) - std::begin(FMODES)) % 3);
            bool orca = r["orca"].b();
            reader_btn->set_visible(orca);
            reader_row->set_subtitle(orca ? tr("Orca가 화면의 내용을 소리 내어 읽어 줍니다") : tr("DelayOS에는 화면 읽기 프로그램이 들어 있지 않습니다"));
        }));
    }

    // a value that was not saved goes back to the saved one (fresh read), with a toast
    void apply(const char *fn, Json args) {
        ctx->call(fn, std::move(args), guard([this](const Json &r) {
            load();
            if (r.has("error") || !r["ok"].truthy()) ctx->toast(tr("설정을 바꾸지 못했습니다"), "g:cross");
        }));
    }
};
} // namespace
DS_SETTINGS_PAGE("accessibility", AccessibilityPage);
} // namespace ds::settings
