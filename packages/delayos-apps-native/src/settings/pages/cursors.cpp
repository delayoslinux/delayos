// 하는 일: 설정 › 개인 설정 › 마우스 포인터 페이지예요. 포인터 크기와 모양(테마)을 고르고 테마마다 화살표 미리보기를 보여 줘요.
// 부르는 곳: app.cpp 가 registry id "cursors" 로 만들어요. 뒷단: sb/looks.cpp (looks.cursors, looks.set_cursor). Port of Cursors.qml.
#include "../s6ui.h"

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace ds::settings::s6;

// the theme tiles (QML Grid of Rectangles): 4 columns wider than 560 px, else 3; 104 px high, 10 px apart
class CursorGrid : public Widget {
public:
    struct Tile { std::string id, name, preview; };
    std::vector<Tile> tiles;
    std::string current;
    std::function<void(const std::string &)> picked;
    CursorGrid() { halign = Align::Fill; }
    int cols(float w) const { return w > 560 ? 4 : 3; }
    Size measure(float avail_w) override {
        int n = int(tiles.size()), c = cols(avail_w);
        int r = (n + c - 1) / c;
        return {avail_w, r ? r * 104.f + (r - 1) * 10.f : 0.f};
    }
    Rect tile_rect(int i) const {
        int c = cols(rect.w);
        float cw = std::floor((rect.w - 10.f * (c - 1)) / c);
        return {rect.x + (i % c) * (cw + 10), rect.y + (i / c) * 114.f, cw, 104};
    }
    int at(float x, float y) const {
        for (size_t i = 0; i < tiles.size(); i++) {
            Rect r = tile_rect(int(i));
            if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) return int(i);
        }
        return -1;
    }
    bool focusable() const override { return false; }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = theme::get();
        for (size_t i = 0; i < tiles.size(); i++) {
            Rect r = tile_rect(int(i));
            bool sel = tiles[i].id == current;
            c.round(r, theme::T::rMd, (int(i) == hot_ && !sel) ? t.cardHover() : t.card());
            if (sel) c.border(r, theme::T::rMd, 2, t.accent);
            else c.border(r, theme::T::rMd, 1, t.dark ? Color::white(0.035f) : Color::rgb(0xE9E9EC));
            if (!tiles[i].preview.empty()) draw_icon(c, tiles[i].preview, {r.x + (r.w - 40) / 2, r.y + 18, 40, 40});
            else draw_glyph(c, "cursor", r.x + r.w / 2, r.y + 38, 28, t.text2());
            Text tx;
            tx.str = tiles[i].name;
            tx.size = 12;
            tx.weight = sel ? Weight::SemiBold : Weight::Normal;
            const TextLayout &l = tx.at(c.scale(), r.w - 16);
            float w = std::min(l.width(), r.w - 16);
            c.text(l, r.x + (r.w - w) / 2, r.y + 70 + l.ascent(), sel ? t.text1() : t.text2());
        }
    }
    void on_move(float x, float y) override { int h = at(x, y); if (h != hot_) { hot_ = h; update(); } }
    void on_hover(bool on) override { if (!on && hot_ != -1) { hot_ = -1; update(); } }
    bool on_press(float, float, int b) override { return b == 0x110; }
    void on_click(float x, float y, int b) override {
        int i = at(x, y);
        if (b == 0x110 && i >= 0 && tiles[size_t(i)].id != current && picked) picked(tiles[size_t(i)].id);
    }
    uint32_t cursor_shape() const override { return hot_ >= 0 ? 1 : 0; }
private:
    int hot_ = -1;
};

class CursorsPage : public Page {
public:
    Json c;
    PickDropdown *sizeDd;
    CursorGrid *grid;
    std::string picked_;
    bool loading = false;

    void build(Box *b) override {
        auto *r = key(mkrow(b, tr("크기"), tr("마우스 포인터의 크기"), "g:cursor"), "c-size");
        sizeDd = dd_row(r, {}, 0, guard([this](int i) {
            if (!loading) apply(cur(), sizes()[size_t(i)]);
        }), 120);
        key(b->add<SectionHeader>(tr("포인터 모양")), "c-theme");
        grid = b->add<CursorGrid>();
        grid->picked = guard([this](const std::string &id) { apply(id, c["size"].truthy() ? c["size"].i() : 24); });
    }
    void shown() override { load(); }
    std::string cur() const { return picked_.empty() ? c["current"].str() : picked_; }
    std::vector<long> sizes() const {
        std::vector<long> l{24, 32, 48, 64, 96};
        long s = long(c["size"].i());
        if (s && std::find(l.begin(), l.end(), s) == l.end()) { l.push_back(s); std::sort(l.begin(), l.end()); }
        return l;
    }
    void load() {
        ctx->call("looks.cursors", Json::arr(), guard([this](const Json &r) {
            if (!r.has("error")) {
                c = r;
                loading = true;
                std::vector<std::string> n;
                auto sl = sizes();
                for (long s : sl) n.push_back(std::to_string(s));
                int i = int(std::find(sl.begin(), sl.end(), long(c["size"].i())) - sl.begin());
                dd_set(sizeDd, n, i < int(sl.size()) ? i : 0);
                loading = false;
                grid->tiles.clear();
                for (size_t k = 0; k < c["themes"].size(); k++) {
                    const Json &t = c["themes"][k];
                    grid->tiles.push_back({t["id"].str(), t["name"].str(), t["preview"].str()});
                }
            }
            picked_.clear();
            grid->current = cur();
            grid->relayout();
            grid->update();
        }));
    }
    void apply(const std::string &theme, long size) {
        picked_ = theme;
        grid->current = theme;
        grid->update();
        ctx->call("looks.set_cursor", Json::arr({theme, size}), guard([this](const Json &r) {
            bool ok = !r.has("error") && r["ok"].type() == Json::Bool && r["ok"].b();
            load();
            if (!ok) ctx->toast(tr("마우스 포인터를 바꾸지 못했습니다"), "g:cross");
        }));
    }
};
} // namespace
DS_SETTINGS_PAGE("cursors", CursorsPage);
} // namespace ds::settings
