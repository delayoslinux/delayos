// 하는 일: 게임 컨트롤러 페이지예요. 연결된 게임패드를 보여 주고, 고른 것의 스틱·트리거·버튼을 실시간으로 보여 줘요.
// 부르는 곳: app.cpp 가 registry id "gamepads" 로 만들어요. 뒷단: sb/gamepad.cpp (gamepad.devices/start/poll/stop).
// Port of qml/pages/GameControllers.qml. 보이지 않으면 읽기도, 타이머도 멈춰요.
#include "../s5util.h"

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace s5;

// the bar of one axis: fills from the middle towards the value (-1..1)
class AxisBar : public Widget {
public:
    float val = 0;
    AxisBar() { fixed_h = 8; stretch = 1; }
    Size measure(float) override { return {120, 8}; }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = theme::get();
        Rect r{rect.x, rect.y, rect.w, 8};
        c.round(r, 4, t.dark ? Color::white(0.08f) : Color::rgb(0x000000).with_alpha(0.07f));
        float half = r.w / 2, w = std::fabs(val) * half;
        if (w > 0.5f) c.round({r.x + half + std::min(0.f, val) * half, r.y, w, 8}, 4, t.accent);
        c.round({r.x + half - 0.5f, r.y, 1, 8}, 0, t.dark ? Color::white(0.4f) : Color::rgb(0x000000).with_alpha(0.35f));
    }
};

class GamepadsPage : public Page {
public:
    Label *none = nullptr;
    Box *list = nullptr, *test = nullptr, *axes = nullptr, *btns = nullptr;
    Label *hint = nullptr;
    SectionHeader *test_head = nullptr;
    Json pads, live;
    std::string sel;
    bool polling = false, active = false;
    int t_list = -1, t_poll = -1;

    ~GamepadsPage() override { stop_timers(); }

    void build(Box *b) override {
        none = sub_text(b, tr("연결된 게임 컨트롤러가 없습니다. USB로 연결하거나 Bluetooth 페이지에서 페어링하세요."));
        list = b->add<Box>(Box::Column, 4);
        test_head = b->add<SectionHeader>(tr("시험"));
        test = b->add<CardBox>(Box::Column, 8);
        static_cast<CardBox *>(test)->padding(16);
        hint = sub_text(test, tr("스틱과 트리거를 움직이고 버튼을 눌러 보세요."));
        axes = test->add<Box>(Box::Column, 8);
        btns = test->add<Box>(Box::Column, 6);
        show_test(false);
    }

    void show_test(bool on) { test_head->set_visible(on); test->set_visible(on); }

    void shown() override {
        active = true;
        load();
        if (!sel.empty()) ctx->call("gamepad.start", Json::arr({sel}), [](const Json &) {});
        arm();
    }
    void hidden() override {
        active = false;
        stop_timers();
        ctx->call("gamepad.stop", Json::arr(), [](const Json &) {});
    }
    void stop_timers() {
        if (t_list >= 0) Loop::get().cancel(t_list);
        if (t_poll >= 0) Loop::get().cancel(t_poll);
        t_list = t_poll = -1;
    }
    void arm() {
        stop_timers();
        if (!active) return;
        t_list = Loop::get().after(2000, guard([this] { t_list = -1; load(); arm_list(); }));
        arm_poll();
    }
    void arm_list() { if (active && t_list < 0) t_list = Loop::get().after(2000, guard([this] { t_list = -1; load(); arm_list(); })); }
    // 20 polls a second while a pad is under test; stops once the reader reports an error
    void arm_poll() {
        if (!active || t_poll >= 0 || sel.empty() || (live.is_obj() && live.has("error"))) return;
        t_poll = Loop::get().after(50, guard([this] { t_poll = -1; poll(); arm_poll(); }));
    }

    void load() {
        ctx->call("gamepad.devices", Json::arr(), guard([this](const Json &r) {
            if (!r.is_arr()) return;
            pads = r;
            bool still = false;
            for (size_t k = 0; k < r.size(); k++) if (r[k]["js"].str() == sel) still = true;
            list_rows();
            bool gone = live.is_obj() && live["error"].str() == "gone";
            if (!still || (!sel.empty() && gone)) select(still ? sel : (r.size() ? r[size_t{0}]["js"].str() : std::string()));
        }));
    }

    void select(const std::string &js) {
        sel = js;
        live = Json();
        axes->clear(); btns->clear();
        if (!js.empty()) ctx->call("gamepad.start", Json::arr({js}), [](const Json &) {});
        else ctx->call("gamepad.stop", Json::arr(), [](const Json &) {});
        show_test(!js.empty());
        list_rows();
        arm_poll();
        ctx->window()->request_layout();
    }

    void poll() {
        if (polling || sel.empty()) return;
        polling = true;
        std::string js = sel;
        ctx->call("gamepad.poll", Json::arr({js}), guard([this, js](const Json &r) {
            polling = false;
            if (js != sel) return;
            if (r.has("error")) { if (r.has("running")) { live = r; hint_text(); } return; }
            if (!r["running"].b()) { if (active) ctx->call("gamepad.start", Json::arr({js}), [](const Json &) {}); return; }
            live = r;
            update_live();
        }));
    }

    void hint_text() {
        hint->set_text(live["error"].str() == "open" ? tr("이 컨트롤러를 열 수 없습니다. 다시 연결해 보세요.")
                                                     : tr("스틱과 트리거를 움직이고 버튼을 눌러 보세요."));
    }

    std::string pad_text(const Json &p) {
        std::string bus = p["bus"].str();
        std::string t = bus == "usb" ? tr("USB") : bus == "bluetooth" ? "Bluetooth" : tr("연결됨");
        const Json &bat = p["battery"];
        if (bat.is_obj()) {
            std::string lv = bat["level"].str();
            if (bat["percent"].is_num()) t += " · " + arg(tr("배터리 %1%"), bat["percent"].i());
            else if (!lv.empty() && lv != "Unknown") {
                std::string n = lv == "Critical" ? tr("매우 부족") : lv == "Low" ? tr("부족") : lv == "Normal" ? tr("보통")
                              : lv == "High" ? tr("많음") : lv == "Full" ? tr("가득 참") : lv;
                t += " · " + arg(tr("배터리 %1"), n);
            }
            if (bat["charging"].b()) t += " · " + tr("충전 중");
        }
        return t;
    }

    void list_rows() {
        size_t n = pads.is_arr() ? pads.size() : 0;
        none->set_visible(n == 0);
        list->clear();
        for (size_t k = 0; k < n; k++) {
            std::string js = pads[k]["js"].str();
            auto *r = row(list, pads[k]["name"].str(), pad_text(pads[k]), "g:gamepad");
            r->clicked = [this, js] { select(js); };
            auto *b = new Button(sel == js ? tr("시험 중") : tr("시험"), [this, js] { select(js); });
            b->variant = sel == js ? Button::Accent : Button::Ghost;
            r->set_control(b);
        }
        ctx->window()->request_layout();
    }

    // bars and buttons follow the reading; the rows are rebuilt only when their count changes
    void update_live() {
        const Json &ax = live["axes"], &an = live["axisNames"], &bs = live["buttons"], &bn = live["buttonNames"];
        size_t na = ax.is_arr() ? ax.size() : 0, nb = bs.is_arr() ? bs.size() : 0;
        bool relay = false;
        if (bars.size() != na) {
            axes->clear(); bars.clear(); vals.clear();
            for (size_t k = 0; k < na; k++) {
                auto *r = axes->add<Box>(Box::Row, 12);
                auto *nm = r->add<Label>(k < an.size() && !an[k].str().empty() ? an[k].str() : "Axis " + std::to_string(k), 13);
                nm->tone = Tone::Secondary; nm->fixed_w = 80;
                bars.push_back(r->add<AxisBar>());
                auto *v = r->add<Label>(" 0.00", 13);
                v->tone = Tone::Secondary; v->fixed_w = 48; v->text_align = Align::End;
                vals.push_back(v);
            }
            relay = true;
        }
        for (size_t k = 0; k < na; k++) {
            float v = (float)ax[k].d();
            if (bars[k]->val != v) {
                bars[k]->val = v; bars[k]->update();
                char buf[16]; snprintf(buf, sizeof buf, "%s%.2f", v >= 0 ? " " : "", v);
                vals[k]->set_text(buf);
            }
        }
        if (chips.size() != nb) {
            btns->clear(); chips.clear(); chip_on.clear();
            Box *row_ = nullptr;
            for (size_t k = 0; k < nb; k++) {
                if (k % 10 == 0) row_ = btns->add<Box>(Box::Row, 6);
                auto *c = row_->add<Box>(Box::Row, 0);
                c->padding(5, 9); c->radius = 6; c->fixed_h = 28;
                c->add<Label>(k < bn.size() && !bn[k].str().empty() ? bn[k].str() : "#" + std::to_string(k + 1), 12)->halign = Align::Center;
                chips.push_back(c); chip_on.push_back(-1);
            }
            relay = true;
        }
        const auto &t = theme::get();
        for (size_t k = 0; k < nb; k++) {
            int on = bs[k].truthy() ? 1 : 0;
            if (chip_on[k] != on) {
                chip_on[k] = on;
                chips[k]->bg = on ? t.accent : (t.dark ? Color::white(0.08f) : Color::rgb(0x000000).with_alpha(0.05f));
                chips[k]->update();
            }
        }
        if (relay) ctx->window()->request_layout();
    }

    std::vector<AxisBar *> bars;
    std::vector<Label *> vals;
    std::vector<Box *> chips;
    std::vector<int> chip_on;
};
} // namespace
DS_SETTINGS_PAGE("gamepads", GamepadsPage);
} // namespace ds::settings
