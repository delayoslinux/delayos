// 하는 일: 설정 › 시간 및 언어 › 지역 형식 페이지예요. 기본 지역과 숫자·시간·통화·측정 단위·용지 크기 형식을 따로 고르고 보기를 보여 줘요.
// 부르는 곳: app.cpp 가 registry id "regionfmt" 로 만들어요. 뒷단: sb/regionfmt.cpp. Port of RegionFormats.qml.
#include "../s6ui.h"

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace ds::settings::s6;

struct Cat { const char *cat, *title, *icon, *key; };
const Cat kCats[] = {
    {"LC_NUMERIC", "숫자", "accessories-calculator", "rf-number"},
    {"LC_TIME", "시간", "chronometer", "rf-time"},
    {"LC_MONETARY", "통화", "wallet-open", "rf-money"},
    {"LC_MEASUREMENT", "측정 단위", "measure", "rf-measure"},
    {"LC_PAPER", "용지 크기", "document-print", "rf-paper"},
};

class RegionPage : public Page {
public:
    Json st;
    SettingsRow *rlang = nullptr;
    PickDropdown *ddl = nullptr;
    std::vector<SettingsRow *> rows;
    std::vector<PickDropdown *> dds;
    bool loading = false;

    void build(Box *b) override {
        mkrow(b, tr("바꾼 형식은 다시 로그인하면 적용됩니다"), tr("이 PC에 준비된 지역만 고를 수 있습니다"), "dialog-information");
        b->add<SectionHeader>(tr("지역"));
        rlang = key(mkrow(b, tr("기본 지역"), tr("따로 고르지 않은 형식은 이 지역을 따릅니다"), "globe"), "rf-region");
        ddl = dd_row(rlang, {}, -1, guard([this](int i) {
            if (!loading && i >= 0 && i < int(st["list"].size())) apply("regionfmt.set_lang", Json::arr({st["list"][size_t(i)]["id"].str()}));
        }), 240);
        b->add<SectionHeader>(tr("형식"));
        for (size_t n = 0; n < std::size(kCats); n++) {
            const Cat &c = kCats[n];
            auto *row = key(mkrow(b, tr(c.title), "", c.icon), c.key);
            std::string cat = c.cat;
            auto *d = dd_row(row, {}, 0, guard([this, cat](int i) {
                if (loading) return;
                apply("regionfmt.set_cat", Json::arr({cat, i <= 0 || i - 1 >= int(st["list"].size()) ? std::string()
                                                                  : st["list"][size_t(i - 1)]["id"].str()}));
            }), 240);
            rows.push_back(row);
            dds.push_back(d);
        }
    }
    void shown() override { load(); }

    int idx(const std::string &id) const {
        for (size_t k = 0; k < st["list"].size(); k++) if (st["list"][k]["id"].str() == id) return int(k);
        return -1;
    }
    void load() {
        ctx->call("regionfmt.state", Json::arr(), guard([this](const Json &r) {
            if (r.has("error") || !r.has("list")) return;
            st = r;
            loading = true;
            std::vector<std::string> labels;
            for (size_t k = 0; k < st["list"].size(); k++) labels.push_back(st["list"][k]["label"].str());
            int li = idx(st["lang"].str());
            dd_set(ddl, labels, std::max(0, li));
            std::string langLabel = li >= 0 ? labels[size_t(li)] : st["lang"].str();
            for (size_t n = 0; n < std::size(kCats); n++) {
                std::vector<std::string> items{fmt1(tr("지역과 같게 (%1)"), langLabel)};
                items.insert(items.end(), labels.begin(), labels.end());
                std::string saved = st["cats"][kCats[n].cat].str(), sample = st["samples"][kCats[n].cat].str();
                dd_set(dds[n], items, saved.empty() ? 0 : std::max(0, idx(saved) + 1));
                rows[n]->set_subtitle(sample.empty() ? "" : fmt1(tr("예: %1"), sample));
            }
            loading = false;
        }));
    }
    // saved: re-login toast; refused: the dropdowns go back to what is stored
    void apply(const char *fn, Json args) {
        ctx->call(fn, std::move(args), guard([this](const Json &r) {
            if (!r.has("error") && r["ok"].b() && r["ok"].type() == Json::Bool) ctx->toast(tr("다시 로그인하면 적용됩니다"));
            else ctx->toast(tr("지역 형식을 바꾸지 못했습니다"), "g:cross");
            load();
        }));
    }
};
} // namespace
DS_SETTINGS_PAGE("regionfmt", RegionPage);
} // namespace ds::settings
