// 하는 일: 설정 › 앱 › 파일 형식별 기본 앱 페이지예요. 자주 쓰는 형식 목록과 이름·확장자 검색으로, 형식마다 여는 기본 앱을 골라요.
// 부르는 곳: app.cpp 가 registry id "filetypes" 로 만들어요. 뒷단: sb/filetypes.cpp (list_types, by_ext, set_default). Port of FileTypes.qml.
#include "../s6ui.h"

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace ds::settings::s6;

constexpr size_t kMaxShown = 40;

class FileTypesPage : public Page {
public:
    Json common, all, apps, defs, extHit;
    bool loaded = false;
    std::string q;
    Label *loading, *hint, *none, *more;
    SectionHeader *common_hdr;
    Box *list;
    TextField *field;
    int timer = -1;
    std::vector<Json> shown_;

    void build(Box *b) override {
        field = b->add<TextField>(tr("파일 형식 또는 확장자 검색 (예: .mkv)"));
        field->glyph = "search";
        field->fixed_w = 320;
        field->halign = Align::Start;
        field->changed = [this](const std::string &t) {
            if (timer >= 0) Loop::get().cancel(timer);
            timer = Loop::get().after(150, guard([this, t] { timer = -1; q = t; search(); }));
        };
        loading = b->add<Label>(tr("파일 형식을 불러오는 중…"), 13);
        loading->tone = Tone::Secondary;
        common_hdr = b->add<SectionHeader>(tr("자주 쓰는 형식"));
        common_hdr->set_visible(false);
        list = b->add<Box>(Box::Column, 4);
        hint = b->add<Label>("", 13);
        hint->tone = Tone::Secondary;
        hint->wrap = true;
        none = b->add<Label>(tr("찾는 형식이 없습니다."), 13);
        none->tone = Tone::Secondary;
        none->set_visible(false);
        more = b->add<Label>("", 13);
        more->tone = Tone::Secondary;
        more->set_visible(false);
    }
    ~FileTypesPage() override { if (timer >= 0) Loop::get().cancel(timer); }
    void shown() override {
        ctx->call("filetypes.list_types", Json::arr(), guard([this](const Json &r) {
            if (r.is_null() || r.has("error")) return;
            defs = Json::obj();
            for (const Json *l : {&r["common"], &r["all"]})
                for (size_t k = 0; k < l->size(); k++) defs.set((*l)[k]["m"].str(), (*l)[k]["def"]);
            apps = r["apps"]; common = r["common"]; all = r["all"];
            loaded = true;
            search();
        }));
    }
    static bool match(const Json &x, const std::string &f) {
        if (sk::contains(sk::lower(x["d"].str()), f) || sk::contains(x["m"].str(), f)) return true;
        for (size_t k = 0; k < x["e"].size(); k++) if (sk::contains("." + x["e"][k].str(), f)) return true;
        return false;
    }
    std::string ext_text(const Json &x) const {
        if (!x["e"].size()) return x["m"].str();
        std::string o;
        for (size_t k = 0; k < x["e"].size(); k++) o += (k ? ", ." : ".") + x["e"][k].str();
        return o;
    }
    void search() {
        extHit = Json();
        std::string f = sk::lower(sk::strip(q));
        // ".xyz" that no listed type has: ask the mime database which type it is
        bool ext = f.size() > 1 && f[0] == '.' && f.size() <= 33;
        for (size_t k = 1; ext && k < f.size(); k++) ext = isalnum((unsigned char)f[k]) || f[k] == '_' || f[k] == '+' || f[k] == '-';
        if (ext) {
            std::string orig = sk::strip(q);
            ctx->call("filetypes.by_ext", Json::arr({orig}), guard([this, orig](const Json &r) {
                if (sk::strip(q) != orig || !r["m"].truthy()) return;
                for (auto &x : shown_) if (x["m"].str() == r["m"].str()) return;
                for (auto &[k, v] : r["names"].fields()) apps.set(k, v);
                defs.set(r["m"].str(), r["def"]);
                extHit = r;
                rebuild();
            }));
        }
        rebuild();
    }
    void rebuild() {
        std::string f = sk::lower(sk::strip(q));
        shown_.clear();
        size_t found_all = 0;
        if (f.empty()) {
            for (size_t k = 0; k < common.size(); k++) shown_.push_back(common[k]);
        } else {
            if (extHit.is_obj()) shown_.push_back(extHit);
            size_t n = 0;
            for (const Json *l : {&common, &all})
                for (size_t k = 0; k < l->size(); k++)
                    if (match((*l)[k], f)) { found_all++; if (n < kMaxShown) { shown_.push_back((*l)[k]); n++; } }
        }
        list->clear();
        for (auto &x : shown_) add_row(x, !f.empty());
        loading->set_visible(!loaded);
        common_hdr->set_visible(loaded && f.empty());
        size_t total = common.size() + all.size();
        hint->set_visible(loaded && f.empty());
        hint->set_text(fmt1(tr("다른 형식은 위 칸에서 이름이나 확장자로 찾으세요 (모두 %1개)."), std::to_string(total)));
        none->set_visible(!f.empty() && shown_.empty());
        size_t fl = shown_.size() - (extHit.is_obj() && !f.empty() ? 1 : 0);
        more->set_visible(!f.empty() && found_all > fl);
        more->set_text(fmt2(tr("%1개 중 %2개만 표시합니다. 더 자세히 입력하세요."), std::to_string(found_all), std::to_string(fl)));
    }
    void add_row(const Json &x, bool searching) {
        static const std::pair<const char *, const char *> groups[] = {{"photo", "사진"}, {"video", "동영상"}, {"music", "음악"},
                                                                      {"doc", "문서"}, {"archive", "압축 파일"}, {"web", "웹"}};
        std::string title = x["d"].str();
        if (x["g"].truthy() && !searching)
            for (auto &g : groups) if (x["g"].str() == g.first) title = tr(g.second) + " · " + title;
        bool has_apps = x["a"].size() > 0;
        auto *row = mkrow(list, title, ext_text(x) + (has_apps ? "" : tr("  ·  이 형식을 여는 앱이 없습니다")),
                          x["ic"].truthy() ? x["ic"].str() : "unknown", Tint::Full);
        std::vector<std::string> names, ids;
        for (size_t k = 0; k < x["a"].size(); k++) {
            std::string id = x["a"][k].str(), nm = apps[id]["n"].str();
            if (nm.empty()) { nm = id; if (sk::ends(nm, ".desktop")) nm.resize(nm.size() - 8); }
            names.push_back(nm);
            ids.push_back(id);
        }
        std::string cur = defs[x["m"].str()].str(), mime = x["m"].str();
        int ci = int(std::find(ids.begin(), ids.end(), cur) - ids.begin());
        auto *d = choice_row(row, title, 220, {});
        d->placeholder = tr("선택 안 됨");
        d->assign(names, ci < int(ids.size()) ? ci : -1);
        d->set_enabled(has_apps);
        d->changed = guard([this, d, mime, ids](int i) {
            if (i < 0 || i >= int(ids.size())) return;
            ctx->call("filetypes.set_default", Json::arr({mime, ids[size_t(i)]}), guard([this, d, mime, ids](const Json &r) {
                if (r.has("def")) defs.set(mime, r["def"]);
                // the dropdown shows what is stored now
                int k = int(std::find(ids.begin(), ids.end(), defs[mime].str()) - ids.begin());
                d->assign(d->list, k < int(ids.size()) ? k : -1);
                if (!(r["ok"].type() == Json::Bool && r["ok"].b())) ctx->toast(tr("기본 앱을 바꾸지 못했습니다"), "g:cross");
            }));
        });
    }
};
} // namespace
DS_SETTINGS_PAGE("filetypes", FileTypesPage);
} // namespace ds::settings
