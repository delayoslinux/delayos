// 하는 일: 설정 › 시간 및 언어 페이지예요. 현재 시각, 자동 시간, 표준 시간대, 날짜·시간 직접 설정, 표시 언어, 지역 형식, 자판 배열을 바꿔요.
// 부르는 곳: app.cpp 가 registry id "time" 으로 만들어요. 뒷단: sb/timelang.cpp. Port of Time.qml.
#include "../s6ui.h"
#include "ui/edit.h"

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace ds::settings::s6;

class TimePage : public Page {
public:
    Json st, fmt;
    std::vector<std::string> zones;
    FitLabel *now;
    Label *tz;
    Toggle *ntp;
    ChoiceDropdown *tzdd, *fmtdd;
    PickDropdown *langdd;
    SettingsRow *r_manual, *r_fmt, *r_ime;
    TextField *date, *tim;
    Button *setbtn;
    Box *layouts = nullptr;
    std::vector<std::pair<std::string, Toggle *>> ltogs;
    bool loading = false, timeBusy = false;

    void build(Box *b) override {
        auto *card = b->add<CardBox>(Box::Row, 16);
        card->padding(18);
        card->fixed_h = 80;
        card->valign = Align::Fill;
        auto *ic = card->add<FileIcon>("/usr/share/delayos/apps/settings/qml/glyphs/nav-time.svg", 36);
        ic->valign = Align::Center;
        auto *col = card->add<Box>(Box::Column, 2);
        col->valign = Align::Center;
        now = col->add<FitLabel>(20, Weight::SemiBold);
        tz = col->add<Label>("", 12);
        tz->tone = Tone::Secondary;

        b->add<SectionHeader>(tr("날짜 및 시간"));
        auto *rn = mkrow(b, tr("자동으로 시간 설정"), tr("인터넷 시간 서버와 동기화"), "chronometer");
        ntp = tog_row(rn, true, guard([this](bool on) {
            if (loading) return;
            st.set("ntp", Json(on));
            upd_manual();
            ctx->call("timelang.set_ntp", Json::arr({on}), guard([this](const Json &) { load(); }));
        }));
        auto *rz = key(mkrow(b, tr("표준 시간대"), "", "globe"), "tz");
        tzdd = choice_row(rz, tr("표준 시간대"), 240, guard([this](int i) {
            if (loading || i < 0 || i >= int(zones.size())) return;
            ctx->call("timelang.set_timezone", Json::arr({zones[size_t(i)]}), guard([this](const Json &r) {
                if (r.has("error") || !(r["ok"].type() == Json::Bool && r["ok"].b())) ctx->toast(tr("표준 시간대를 바꾸지 못했습니다"), "g:cross");
                load();
            }));
        }));
        r_manual = key(mkrow(b, tr("날짜 및 시간 직접 설정"), "", "view-calendar"), "t-manual");
        auto *mc = new Box(Box::Row, 8);
        date = mc->add<TextField>("YYYY-MM-DD");
        date->fixed_w = 118;
        tim = mc->add<TextField>("HH:MM");
        tim->fixed_w = 74;
        tim->submitted = [this] { set_time(); };
        setbtn = mc->add<Button>(tr("변경"), [this] { set_time(); });
        setbtn->variant = Button::Accent;
        r_manual->set_control(mc);

        b->add<SectionHeader>(tr("언어 및 지역"));
        auto *rl = key(mkrow(b, tr("표시 언어"), tr("설정, 파일 탐색기 같은 DelayOS 기능에 사용하는 언어. 다시 로그인하면 적용됩니다."), "g:lang"), "lang");
        langdd = dd_row(rl, {}, 0, guard([this](int i) {
            if (loading || i < 0 || i >= int(st["langs"].size())) return;
            ctx->call("timelang.set_lang", Json::arr({st["langs"][size_t(i)]["id"].str()}), guard([this](const Json &r) {
                load();
                if (r["ok"].b()) ctx->toast(tr("다시 로그인하면 적용됩니다")); else ctx->toast(tr("언어를 바꾸지 못했습니다"), "g:cross");
            }));
        }), 200);
        r_fmt = key(mkrow(b, tr("지역 형식"), tr("날짜, 시간, 숫자 및 통화 표시 형식"), "g:lang"), "t-formats");
        fmtdd = choice_row(r_fmt, tr("지역 형식"), 240, guard([this](int i) {
            if (loading || i < 0 || i >= int(fmt["list"].size())) return;
            ctx->call("timelang.set_formats", Json::arr({fmt["list"][size_t(i)]["id"].str()}), guard([this](const Json &r) {
                if (r["ok"].b()) ctx->toast(tr("다시 로그인하면 적용됩니다")); else ctx->toast(tr("지역 형식을 바꾸지 못했습니다"), "g:cross");
                load_formats();
            }));
        }));
        auto *ro = mkrow(b, tr("다른 지역 형식"), tr("숫자, 시간, 통화, 측정 단위, 용지 크기를 따로 바꾸기"), "configure");
        ro->chevron = true;
        ro->clicked = [this] { ctx->navigate("regionfmt"); };

        key(b->add<SectionHeader>(tr("키보드")), "kbd");
        layouts = b->add<Box>(Box::Column, 4);
        r_ime = mkrow(b, "", tr("한글 입력 방식과 단축키"), "input-keyboard-virtual");
        r_ime->chevron = true;
        r_ime->clicked = [this] { sk::detach(st["ime"].str() == "kime" ? std::vector<std::string>{"kime-indicator"} : std::vector<std::string>{"fcitx5-configtool"}); };
        auto *rk = mkrow(b, tr("키보드 단축키"), tr("Windows와 같은 단축키 · Win+S 검색, Win+V 클립보드, Win+Shift+S 캡처"), "input-keyboard");
        rk->chevron = true;
        rk->clicked = [this] { ctx->navigate("shortcuts"); };
    }
    void shown() override {
        load();
        load_formats();
        if (zones.empty())
            ctx->call("timelang.timezones", Json::arr(), guard([this](const Json &r) {
                if (!r.is_arr()) return;
                zones.clear();
                for (size_t k = 0; k < r.size(); k++) zones.push_back(r[k].str());
                fill_tz();
            }));
    }
    void upd_manual() {
        bool n = st["ntp"].b();
        r_manual->set_enabled(!n);
        r_manual->set_subtitle(n ? tr("자동으로 시간 설정을 끄면 바꿀 수 있습니다") : tr("날짜는 2026-12-31, 시간은 24시간제 14:30처럼 입력"));
    }
    void fill_tz() {
        loading = true;
        int i = int(std::find(zones.begin(), zones.end(), st["timezone"].str()) - zones.begin());
        tzdd->assign(zones, i < int(zones.size()) ? i : -1);
        loading = false;
    }
    void load() {
        ctx->call("timelang.state", Json::arr(), guard([this](const Json &r) {
            if (r.has("error") || !r.is_obj()) return;
            st = r;
            loading = true;
            now->set_text(st["now"].str());
            tz->set_text(st["timezone"].str());
            ntp->set_checked(st["ntp"].b(), false);
            upd_manual();
            if (!zones.empty()) fill_tz();
            date->set_text(st["date"].str());
            tim->set_text(st["time"].str());
            std::vector<std::string> ln;
            int li = 0;
            for (size_t k = 0; k < st["langs"].size(); k++) {
                ln.push_back(st["langs"][k]["label"].str());
                if (st["langs"][k]["id"].str() == st["lang"].str()) li = int(k);
            }
            dd_set(langdd, ln, li);
            fill_layouts();
            bool ime = st["ime"].truthy();
            r_ime->set_visible(ime);
            r_ime->set_title(tr("한국어 입력기 (") + st["ime"].str() + ")");
            loading = false;
        }));
    }
    bool has_layout(const std::string &id) const {
        for (size_t k = 0; k < st["layouts"].size(); k++) if (st["layouts"][k].str() == id) return true;
        return false;
    }
    void fill_layouts() {
        const Json &ch = st["layoutChoices"];
        bool same = ltogs.size() == ch.size();
        for (size_t k = 0; same && k < ch.size(); k++) same = ltogs[k].first == ch[k]["id"].str();
        if (!same) {
            layouts->clear();
            ltogs.clear();
            for (size_t k = 0; k < ch.size(); k++) {
                std::string id = ch[k]["id"].str();
                auto *row = mkrow(layouts, ch[k]["label"].str(), id == "kr" ? tr("한/영 키나 Win+Space로 한글과 영어를 전환합니다") : "", "input-keyboard");
                Toggle *t = tog_row(row, false, guard([this, id](bool on) { toggle_layout(id, on); }));
                ltogs.emplace_back(id, t);
            }
        }
        // Korean typing runs through the input method (kime / fcitx5), not an xkb layout: the switch follows the input method profile (hangul in the fcitx5 profile; kime is always Korean)
        bool ime = st["ime"].truthy();
        for (auto &[id, t] : ltogs) {
            bool via_ime = ime && id == "kr";
            t->set_checked(via_ime ? st["hangul"].b() : has_layout(id), false);   // "on" only when the profile really has Hangul
            t->set_enabled(!(via_ime && st["ime"].str() == "kime"));
        }
    }
    void toggle_layout(const std::string &id, bool on) {
        if (loading) return;
        if (id == "kr" && st["ime"].truthy()) {
            ctx->call("timelang.set_hangul", Json::arr({on}), guard([this](const Json &) { load(); }));
            return;
        }
        std::vector<std::string> l;
        for (size_t k = 0; k < st["layouts"].size(); k++) l.push_back(st["layouts"][k].str());
        if (on && std::find(l.begin(), l.end(), id) == l.end()) l.push_back(id);
        if (!on) l.erase(std::remove(l.begin(), l.end(), id), l.end());
        if (l.empty()) {   // the last layout cannot be turned off: the switch goes back on
            for (auto &[i2, t] : ltogs) if (i2 == id) t->set_checked(true, false);
            ctx->toast(tr("자판 배열이 하나는 있어야 합니다"), "g:cross");
            return;
        }
        st.set("layouts", Json::strs(l));
        ctx->call("timelang.set_layouts", Json::arr({Json::strs(l)}), guard([this](const Json &) { load(); }));
    }
    void load_formats() {
        ctx->call("timelang.formats", Json::arr(), guard([this](const Json &r) {
            if (!r.has("list")) return;
            fmt = r;
            loading = true;
            std::vector<std::string> n;
            int ci = 0;
            for (size_t k = 0; k < fmt["list"].size(); k++) {
                n.push_back(fmt["list"][k]["label"].str());
                if (fmt["list"][k]["id"].str() == fmt["cur"].str()) ci = int(k);
            }
            fmtdd->assign(n, n.empty() ? -1 : ci);
            std::string sample = fmt["list"].size() ? fmt["list"][size_t(ci)]["sample"].str() : "";
            r_fmt->set_subtitle(sample.empty() ? tr("날짜, 시간, 숫자 및 통화 표시 형식") : fmt1(tr("예: %1"), sample));
            loading = false;
        }));
    }
    void set_time() {
        if (timeBusy) return;
        timeBusy = true;
        setbtn->set_enabled(false);
        ctx->call("timelang.set_time", Json::arr({sk::strip(date->text()), sk::strip(tim->text())}), guard([this](const Json &r) {
            timeBusy = false;
            setbtn->set_enabled(true);
            if (r["ok"].b()) ctx->toast(tr("날짜와 시간을 바꿨습니다"));
            else if (r["msg"].str() == "format") ctx->toast(tr("날짜나 시간 형식이 맞지 않습니다"), "g:cross");
            else ctx->toast(tr("날짜와 시간을 바꾸지 못했습니다"), "g:cross");
            load();
        }));
    }
};
} // namespace
DS_SETTINGS_PAGE("time", TimePage);
} // namespace ds::settings
