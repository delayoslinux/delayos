// 하는 일: 업데이트 확인(pkgs.check_updates: checkupdates + flatpak)과 드라이버 추천(drivers.detect)을 줘요. 설치는 안 해요.
// 부르는 곳: 설정 페이지 Update (ctx->call), 시험 도구 sbcli. Port of syskit/pkgs.py check_updates + syskit/drivers.py.
#include <regex>
#include <unistd.h>
#include "../../common/drivers.h"
#include "sbkit.h"

namespace ds::settings::sb::updates {
namespace {

Json check_updates() {
    Json pac = Json::arr(), fp = Json::arr();
    std::string o;
    if (access("/usr/bin/checkupdates", X_OK) == 0) {
        Run r = sh({"checkupdates", "--nocolor"}, 120);
        if (r.rc != 0 && r.rc != 2) return Json::obj({{"error", "offline"}});   // 2 = none; others: offline, timeout
        o = r.out;
    } else {
        o = sh({"pacman", "-Qu"}, 30).out;
    }
    static const std::regex kern("linux(-[a-z0-9]+)*");
    bool kernel = false;
    for (auto &l : sk::lines(o)) {
        auto p = split_ws(l);
        if (p.size() >= 4 && p[2] == "->") {
            pac.push(Json::obj({{"name", p[0]}, {"from", p[1]}, {"to", p[3]}}));
            // kernel packages only (linux, linux-lts, linux-delayos …), not linux-firmware / linux-api-headers
            if (std::regex_match(p[0], kern) && !starts(p[0], "linux-firmware") && !starts(p[0], "linux-api") && !ends(p[0], "-headers"))
                kernel = true;
        }
    }
    for (auto &l : sk::lines(sh({"flatpak", "remote-ls", "--updates", "--columns=application,version,name"}, 120).out)) {
        auto p = sk::split(l, '\t');
        if (p.empty() || p[0].empty()) continue;
        fp.push(Json::obj({{"name", p.size() > 2 && !p[2].empty() ? p[2] : p[0]}, {"id", p[0]}, {"to", p.size() > 1 ? p[1] : std::string()}}));
    }
    long long n = (long long)(pac.size() + fp.size());
    return Json::obj({{"pacman", pac}, {"flatpak", fp}, {"checked", true}, {"count", n}, {"kernel", kernel}});
}

} // namespace

SB_FN("pkgs.check_updates", [](const Json &) -> Json { return check_updates(); });
SB_FN("drivers.detect", [](const Json &) -> Json { return sk::drivers::detect(); });

} // namespace ds::settings::sb::updates
