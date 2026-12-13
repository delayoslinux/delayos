// 하는 일: 복구 페이지에 보여 줄 스냅샷 목록과 복구 파티션 상태를 읽어 와요 (pkexec delay-recovery-info, 암호 없음).
// 부르는 곳: 설정 페이지 Recovery (ctx->call("recovery.status")), 시험 도구 sbcli. Port of sb/recovery.py (같은 결과).
#include "sbkit.h"

namespace ds::settings::sb::recovery {
namespace {

std::string kind_text(const std::string &k) {
    if (k == "pacman-pre") return tr("앱 설치/업데이트 전");
    if (k == "pacman-post") return tr("앱 설치/업데이트 후");
    if (k == "timeline") return tr("자동 (매일)");
    if (k == "manual") return tr("직접 만듦");
    if (k == "rollback") return tr("되돌리기 전 상태");
    if (k == "reset") return tr("초기화 전 상태");
    return "";
}

std::string size_gb(const Json &n) {
    if (n.type() != Json::Int && n.type() != Json::Num && n.type() != Json::Str) return "";
    char b[32];
    snprintf(b, sizeof b, "%.1f GB", double(n.i(0)) / 1073741824.0);
    return b;
}

Json status() {
    Run r = sh({"pkexec", "/usr/lib/delayos/delay-recovery-info"}, 60);
    Json d = Json::obj();
    auto ls = sk::lines(strip(r.out));
    if (!ls.empty()) {
        bool ok = false;
        Json p = Json::parse(ls.back(), &ok);
        if (ok && p.is_obj()) d = p;
    }
    const Json &snap = d["snap"].is_obj() ? d["snap"] : Json::obj();
    const Json &re = d["re"].is_obj() ? d["re"] : Json::obj();
    Json snaps = Json::arr();
    const Json &all = d["snapshots"];
    for (size_t k = all.size(); k-- > 0;) {                     // newest first
        const Json &s = all[k];
        std::string desc = s["desc"].s();
        std::string kind = s.has("kind") ? s["kind"].s() : "manual";
        if (kind == "pacman-pre" || kind == "pacman-post") {
            // snap-pac writes the pacman command line: "pacman -S vlc" -> "vlc" ("--color never" has a value;
            // snapper cuts the text at 72 characters, so the last word of a long command line is a fragment)
            auto raw = split_ws(desc);
            if (desc.size() >= 72 && !raw.empty()) raw.pop_back();
            std::vector<std::string> words;
            for (size_t i = 0; i < raw.size(); i++)
                if (!starts(raw[i], "-") && raw[i] != "pacman" && !(i && raw[i - 1] == "--color")) words.push_back(raw[i]);
            if (words.empty()) desc = tr("시스템 업데이트");
            else {
                std::vector<std::string> head(words.begin(), words.begin() + std::min<size_t>(4, words.size()));
                desc = sk::join(head, ", ");
                if (words.size() > 4) desc += replace_all(tr(" 외 %d개"), "%d", std::to_string(words.size() - 4));
            }
        }
        std::string kt = kind_text(kind);
        snaps.push(Json::obj({{"num", s["num"]}, {"date", s.has("date") ? s["date"] : Json("")}, {"kind", kind}, {"kindText", kt},
                              {"desc", !desc.empty() ? desc : !kt.empty() ? kt : tr("스냅샷")}, {"booted", s["booted"].truthy()}}));
    }
    return Json::obj({
        {"ok", d.size() > 0},
        {"supported", snap["supported"].truthy()}, {"enabled", snap["enabled"].truthy()},
        {"factory", snap["factory"].truthy()}, {"factoryDate", snap.has("factoryDate") ? snap["factoryDate"] : Json("")},
        {"bootedSnapshot", snap["bootedSnapshot"].truthy() ? snap["bootedSnapshot"].i(0) : 0LL}, {"pendingReboot", snap["pendingReboot"].truthy()},
        {"snapshots", snaps},
        {"rePresent", re["present"].truthy()}, {"reSize", size_gb(re.has("sizeBytes") ? re["sizeBytes"] : Json(0))},
        {"reVersion", re.has("version") ? re["version"] : Json("")}, {"reImage", re.has("imageVersion") ? re["imageVersion"] : Json("")},
        {"reEntry", re["menuEntry"].truthy()}, {"rePending", re["pending"].truthy()}, {"uefi", re["uefi"].truthy()},
        {"reReady", re["present"].truthy() && re["menuEntry"].truthy()},
    });
}

} // namespace

SB_FN("recovery.status", [](const Json &) -> Json { return status(); });

} // namespace ds::settings::sb::recovery
