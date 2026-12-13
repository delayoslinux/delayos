// 하는 일: 앱 호환성 페이지의 상태를 읽어요: 딜레이엔진(Wine/Proton), Android(Waydroid), Mac, 다른 Linux 앱(Distrobox),
//          안티치트(delay-eac 결과를 항목 8개 표로 맞춰요). 그리고 지원을 여기서 설치했을 때 앱 선택(pkgs.support_add)을 되살려요.
// 부르는 곳: 설정 페이지 AppSupport (ctx->call), 시험 도구 sbcli. Port of sb/appsupport.py status / eac + syskit/pkgs.py support_add.
// (appsupport.gamecontrols 는 S5 의 gamecontrols.cpp 에 있어요.)
#include <sys/stat.h>
#include <unistd.h>
#include "sbkit.h"

namespace ds::settings::sb::appstatus {
namespace {

std::string edition() {
    std::string s;
    if (!read_file("/var/lib/delay/edition", s)) return "full";
    s = strip(s);
    return s == "lite" || s == "minimal" ? "lite" : "full";
}

bool proton() { return is_file("/usr/share/steam/compatibilitytools.d/proton-delayos/proton") || sk::have("umu-run"); }

// distrobox list only when a container can exist: asking podman otherwise leaves its pause process running
Json boxes() {
    Json a = Json::arr();
    if (!sk::have("distrobox")) return a;
    bool podman = false;
    std::string base = home() + "/.local/share/containers/storage";
    for (auto &d : list_dir(base)) {
        if (!ends(d, "-containers")) continue;
        struct stat st;
        if (stat((base + "/" + d + "/containers.json").c_str(), &st) == 0 && st.st_size > 4) podman = true;
    }
    if (!podman && !exists("/run/docker.pid")) return a;
    auto ls = lines(out({"distrobox", "list", "--no-color"}, 10));
    for (size_t i = 1; i < ls.size(); i++) {
        auto p = split(ls[i], '|');
        if (p.size() > 1) a.push(strip(p[1]));
    }
    return a;
}

Json status() {
    std::string wine, wd;
    parallel({[&] { if (sk::have("wine")) wine = out({"wine", "--version"}); },
              [&] { if (sk::have("waydroid") && exists("/var/lib/waydroid/waydroid.cfg")) wd = out({"waydroid", "status"}, 8); }});
    std::string prefix = home() + "/.local/share/delay/windows";
    bool wd_img = is_dir("/var/lib/waydroid/images") && !list_dir("/var/lib/waydroid/images").empty();
    return Json::obj({
        {"windows", Json::obj({{"wine", wine}, {"umu", sk::have("umu-run")}, {"proton", proton()},
                               {"prefix", is_dir(prefix + "/drive_c")}, {"edition", edition()}})},
        {"android", Json::obj({{"installed", sk::have("waydroid")}, {"initialized", wd_img}, {"running", contains(wd, "RUNNING")}})},
        {"mac", Json::obj({{"installed", sk::have("darling")}})},
        {"linux", Json::obj({{"distrobox", sk::have("distrobox") && sk::have("podman")}, {"boxes", boxes()}})},
    });
}

// ---- anti-cheat
struct EacItem { const char *key, *label; std::vector<const char *> aliases; };
const EacItem EAC_ITEMS[] = {
    {"kernel", "서명된 커널/모듈", {"kernel", "signed_kernel", "signed_modules", "module_signing", "signed"}},
    {"tpm", "TPM 2.0", {"tpm", "tpm2", "tpm_2_0"}},
    {"secure_boot", "보안 부팅", {"secure_boot", "secureboot", "sb"}},
    {"measured_boot", "측정 부팅", {"measured_boot", "measuredboot", "ima"}},
    {"iommu", "IOMMU", {"iommu"}},
    {"lockdown", "커널 잠금", {"lockdown", "kernel_lockdown"}},
    {"kexec", "kexec 비활성화", {"kexec", "kexec_disabled", "no_kexec"}},
    {"bpf_lsm", "BPF LSM", {"bpf_lsm", "bpf", "lsm_bpf"}},
};

// Python str(v) for the JSON values delay-eac prints
std::string pystr(const Json &v) {
    switch (v.type()) {
    case Json::Null: return "None";
    case Json::Bool: return v.b() ? "True" : "False";
    case Json::Int: return std::to_string(v.i());
    case Json::Num: { std::string s = v.dump(); return s.find_first_of(".eE") == std::string::npos ? s + ".0" : s; }
    case Json::Str: return v.s();
    default: return v.dump();
    }
}
std::string norm(const Json &k) { return replace_all(replace_all(lower(pystr(k)), "-", "_"), " ", "_"); }

// any value -> ok | warn | fail | pending | not_required | unknown
std::string st_of(const Json &v) {
    if (v.is_obj()) {
        if (v.has("status")) return st_of(v["status"]);
        for (const char *k : {"ok", "pass", "passed", "enabled", "value", "state"}) if (v.has(k)) return st_of(v[k]);
        return "unknown";
    }
    if (v.type() == Json::Bool) return v.b() ? "ok" : "fail";
    if (v.is_null()) return "unknown";
    std::string s = lower(strip(pystr(v)));
    for (const char *x : {"ok", "warn", "fail", "pending", "not_required", "unknown"}) if (s == x) return s;
    for (const char *x : {"1", "true", "yes", "pass", "passed", "enabled", "on", "active"}) if (s == x) return "ok";
    for (const char *x : {"0", "false", "no", "failed", "disabled", "off"}) if (s == x) return "fail";
    return "unknown";
}

std::string rd(const char *p, const char *def = "") {
    std::string s;
    return read_file(p, s) ? s : def;
}

Json mock() {
    std::string lock = rd("/sys/kernel/security/lockdown", "[none]");
    auto c = [](const char *id, const char *s) { return Json::obj({{"id", id}, {"status", s}}); };
    bool sb = !out({"sh", "-c", "bootctl status 2>/dev/null | grep -i 'secure boot: enabled'"}).empty();
    bool iommu = is_dir("/sys/class/iommu") && !list_dir("/sys/class/iommu").empty();
    return Json::obj({{"state", "not_installed"}, {"summary", ""}, {"next_step", ""}, {"checks", Json::arr({
        c("kernel", "fail"),
        c("tpm", exists("/dev/tpmrm0") ? "ok" : "fail"),
        c("secure_boot", sb ? "ok" : "fail"),
        c("measured_boot", "unknown"),
        c("iommu", iommu ? "ok" : "fail"),
        c("lockdown", contains(lock, "[none]") ? "fail" : "ok"),
        c("kexec", strip(rd("/proc/sys/kernel/kexec_load_disabled")) == "1" ? "ok" : "fail"),
        c("bpf_lsm", contains(rd("/sys/kernel/security/lsm"), "bpf") ? "ok" : "fail"),
    })}});
}

Json eac() {
    Json raw;
    bool is_mock = false;
    if (sk::have("delay-eac") || exists("/usr/local/bin/delay-eac")) {
        std::string o = sh({"delay-eac", "status", "--json"}, 30).out;
        size_t b = o.find('{');
        if (b != std::string::npos) {
            bool ok = false;
            Json p = Json::parse(o.substr(b), &ok);
            if (ok) raw = p;
        }
    }
    if (!raw.is_obj()) { is_mock = true; raw = mock(); }
    const Json &src = raw.has("checks") ? raw["checks"] : raw.has("requirements") ? raw["requirements"] : raw.has("items") ? raw["items"] : raw;
    std::vector<std::pair<std::string, Json>> found;   // a dict in order: the same key again replaces the value
    auto put = [&found](const std::string &k, Json v) {
        for (auto &f : found) if (f.first == k) { f.second = std::move(v); return; }
        found.emplace_back(k, std::move(v));
    };
    if (src.is_arr()) {
        for (size_t i = 0; i < src.size(); i++) {
            const Json &it = src[i];
            if (!it.is_obj()) continue;
            const Json &k = it["id"].truthy() ? it["id"] : it["key"].truthy() ? it["key"] : it["name"].truthy() ? it["name"] : Json("");
            put(norm(k), it);
        }
    } else if (src.is_obj()) {
        for (auto &[k, v] : src.fields()) put(norm(Json(k)), v.is_obj() ? v : Json::obj({{"status", v}}));
    }
    Json items = Json::arr();
    bool all_ok = true;
    for (auto &e : EAC_ITEMS) {
        const Json *it = nullptr;
        for (auto a : e.aliases) {
            for (auto &f : found) if (f.first == a) { it = &f.second; break; }
            if (it) break;
        }
        std::string st = it ? st_of(*it) : "unknown";
        Json d = it && it->is_obj() ? *it : Json::obj();
        bool ok = st == "ok" || st == "warn" || st == "not_required";
        all_ok = all_ok && ok;
        items.push(Json::obj({{"key", e.key}, {"label", d["title"].truthy() ? d["title"] : Json(tr(e.label))}, {"status", st}, {"ok", ok},
                              {"known", st != "unknown"}, {"detail", d.has("detail") ? d["detail"] : Json("")},
                              {"fix", d.has("fix") ? d["fix"] : Json("")}}));
    }
    std::string state = raw.has("state") ? pystr(raw["state"]) : "";
    if (state.empty()) state = all_ok ? "ready" : "check_failed";
    bool ready = raw.has("ready") ? raw["ready"].truthy() : (state == "ready" || state == "ready_waiting_epic");
    const Json &epic = raw["epic_key"].is_obj() ? raw["epic_key"] : Json::obj();
    return Json::obj({{"items", items}, {"state", state}, {"ready", ready},
                      {"playable", raw.has("playable") ? raw["playable"].truthy() : state == "ready"},
                      {"summary", raw.has("summary") ? raw["summary"] : Json("")}, {"next_step", raw.has("next_step") ? raw["next_step"] : Json("")},
                      {"epic", epic.has("detail") ? epic["detail"] : Json("")}, {"mock", is_mock}, {"available", !is_mock}});
}

// ---- pkgs.support_add: a support installed here after 앱 지원 left it out is chosen again (Store section, Start entries)
const char *SUPPORT_KEYS[] = {"Windows", "Android", "Linux", "Mac"};

void hide_entries(const std::string &kind, bool on) {
    if (kind != "Android") return;                                  // SUPPORT_APPS
    const std::string app = "org.delayos.AndroidApps.desktop", appdir = data_home() + "/applications", mine = appdir + "/" + app;
    if (on) {
        std::string s;
        if (read_file(mine, s) && contains(s, "X-DelayOS-HiddenBy=delay-welcome")) unlink(mine.c_str());
        return;
    }
    std::string src;
    if (!read_file("/usr/share/applications/" + app, src) || !contains(src, "[Desktop Entry]")) return;
    // the [Desktop Entry] group with NoDisplay=true and the marker (a key already there is replaced)
    std::string outs, group;
    bool done = false;
    auto flush_extra = [&] { if (group == "[Desktop Entry]" && !done) { outs += "NoDisplay=true\nX-DelayOS-HiddenBy=delay-welcome\n"; done = true; } };
    for (auto &l : lines(src)) {
        std::string t = strip(l);
        if (starts(t, "[")) { flush_extra(); group = t; outs += l + "\n"; continue; }
        if (group == "[Desktop Entry]" && (starts(t, "NoDisplay=") || starts(t, "X-DelayOS-HiddenBy="))) continue;
        outs += l + "\n";
    }
    flush_extra();
    mkdirs(appdir);
    write_file(mine, outs);
}

Json support_add(const std::string &kind) {
    bool known = false;
    for (auto k : SUPPORT_KEYS) known = known || kind == k;
    if (!known || sk::kread("delayosrc", "AppChoice", kind, "") != "false") return Json::obj({{"ok", true}});
    for (auto k : SUPPORT_KEYS) {
        bool on = std::string(k) == kind || sk::kread("delayosrc", "AppChoice", k, "") != "false";
        sh({"kwriteconfig6", "--file", "delayosrc", "--group", "AppChoice", "--key", k, on ? "true" : "false"});
        hide_entries(k, on);
    }
    sh({"kbuildsycoca6"}, 60);
    return Json::obj({{"ok", true}});
}

} // namespace

SB_FN("appsupport.status", [](const Json &) -> Json { return status(); });
SB_FN("appsupport.eac", [](const Json &) -> Json { return eac(); });
SB_FN("pkgs.support_add", [](const Json &a) -> Json { return support_add(a[size_t{0}].s()); });

} // namespace ds::settings::sb::appstatus
