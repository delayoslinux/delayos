// 하는 일: 저장소 페이지예요. 드라이브별 사용량과 폴더 종류별 크기를 보여 주고 임시 파일·휴지통·패키지 캐시를 정리해요.
// 부르는 곳: app.cpp 가 registry id "storage" 로 만들어요. 뒷단: sb/system.cpp (storage, clean), delay-sys-helper clean-cache.
// Port of Storage.qml.
#include "../widgets.h"
#include "../s5util.h"

namespace ds::settings {
namespace {
using namespace ds::ui;

// one drive: name + "used / size", an 8 px bar (red over 90 %), "free · fs"
class DriveCard : public Widget {
public:
    std::string name, right, below;
    float frac = 0;
    DriveCard() { fixed_h = 86; }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = theme::get();
        c.round(rect, theme::T::rMd, t.card());
        c.border(rect, theme::T::rMd, 1, t.dark ? Color::white(0.035f) : Color::rgb(0xE9E9EC));
        float x = rect.x + 16, w = rect.w - 32, y = rect.y + 16;
        Text a, r, b;
        a.str = name; a.size = 13; a.weight = Weight::SemiBold;
        r.str = right; r.size = 12;
        b.str = below; b.size = 12;
        draw_icon_tinted(c, x, y + 1);
        const TextLayout &lr = r.at(c.scale());
        const TextLayout &la = a.at(c.scale(), w - 26 - lr.width() - 8);
        float line = std::max(la.height(), 18.f);
        c.text(la, x + 26, y + (line - la.height()) / 2 + la.ascent(), t.text1());
        c.text(lr, x + w - lr.width(), y + (line - lr.height()) / 2 + lr.ascent(), t.text2());
        float by = y + line + 8;
        c.round({x, by, w, 8}, 4, t.sliderTrack());
        if (frac > 0) c.round({x, by, std::max(8.f, w * std::min(1.f, frac)), 8}, 4, frac > 0.9f ? Color::rgb(0xE5484D) : t.accent);
        const TextLayout &lb = b.at(c.scale(), w);
        c.text(lb, x, by + 8 + 8 + lb.ascent(), t.text2());
    }
private:
    void draw_icon_tinted(Canvas &c, float x, float y) { draw_tinted(c, "drive-harddisk", x, y - 1, 18, theme::get().text2()); }
};

class StoragePage : public Page {
public:
    Box *drives = nullptr, *cats = nullptr;
    Spinner *spin = nullptr;
    std::string cleaning;
    Json s;

    void build(Box *b) override {
        drives = b->add<Box>(Box::Column, 4);
        b->add<SectionHeader>(tr("공간 사용"));
        spin = b->add<Spinner>(22);
        cats = b->add<Box>(Box::Column, 4);
        b->add<SectionHeader>(tr("관련 설정"));
        auto *d = b->add<SettingsRow>(tr("디스크 및 볼륨"), tr("파티션 및 드라이브 관리"), "hdd");
        d->set_card(true);
        d->set_subtitle_lines(2);
        d->chevron = true;
        d->clicked = [] { sk::detach({"partitionmanager"}); };
    }

    void shown() override { load(); }

    void load() {
        spin->set_visible(true);
        ctx->call("system.storage", Json::arr(), guard([this](const Json &r) {
            spin->set_visible(false);
            if (r.has("drives")) { s = r; fill(); }
        }));
    }

    void fill() {
        drives->clear();
        for (size_t k = 0; k < s["drives"].size(); k++) {
            const Json &d = s["drives"][k];
            auto *c = drives->add<DriveCard>();
            c->name = d["mount"].str() == "/" ? tr("시스템 (/)") : d["mount"].str();
            c->right = d["used"].str() + tr(" 사용 / ") + d["size"].str();
            c->below = d["free"].str() + tr(" 남음 · ") + d["fs"].str();
            c->frac = float(d["frac"].d());
        }
        cats->clear();
        static const std::pair<const char *, const char *> icons[] = {
            {"cache", "edit-clear-history"}, {"trash", "user-trash"}, {"pkg", "g:package"},
            {"flatpak", "g:bag"}, {"docs", "folder-documents"}, {"games", "g:gamepad"}};
        for (size_t k = 0; k < s["cats"].size(); k++) {
            const Json &c = s["cats"][k];
            std::string key = c["key"].str(), ic = "folder";
            for (auto &p : icons) if (key == p.first) ic = p.second;
            bool g = sk::starts(ic, "g:");
            auto *row = cats->add<SettingsRow>(c["name"].str(), c["size"].str(), g ? ic.substr(2) : "");
            row->set_card(true);
            row->set_subtitle_lines(2);
            if (!g) row->tile_icon = s5::tint_name(ic);
            if (key == "cache" || key == "trash" || key == "pkg") {
                auto *bt = new Button(key == "trash" ? tr("비우기") : tr("정리"));
                bt->set_enabled(cleaning.empty() || cleaning != key);
                bt->clicked = [this, key, bt] { bt->set_enabled(false); clean(key); };   // (fill() here would destroy this very button and the captured key while the click is still running)
                row->set_control(bt);
            }
        }
        ctx->window()->request_layout();
    }

    void clean(std::string key) {
        if (!cleaning.empty()) return;
        cleaning = key;

        if (key == "pkg") {
            ctx->spawn("clean-pkg", {"pkexec", "/usr/lib/delayos/delay-sys-helper", "clean-cache"}, {},
                       guard([this](int rc) {
                           cleaning.clear();
                           load();
                           if (rc == 0) ctx->toast(tr("패키지 캐시를 정리했습니다"));
                           else if (!Ctx::cancelled(rc)) ctx->toast(tr("지우지 못했습니다"), "g:cross");
                       }));
            return;
        }
        ctx->call("system.clean", Json::arr({key}), guard([this](const Json &r) {
            cleaning.clear();
            if (r.has("drives")) s = r;
            fill();
            load();
            if (!r.has("error") && !(r.has("ok") && !r["ok"].truthy())) ctx->toast(tr("정리했습니다"));
            else ctx->toast(tr("지우지 못했습니다"), "g:cross");
        }));
    }
};
} // namespace
DS_SETTINGS_PAGE("storage", StoragePage);
} // namespace ds::settings
