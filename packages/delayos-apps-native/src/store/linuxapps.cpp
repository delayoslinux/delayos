// 하는 일: linuxapps.h 참고.
// 부르는 곳: store 앱 화면, delay-store-sbcli.
#include "linuxapps.h"
#include <algorithm>
#include <cstring>
#include <glob.h>

using sk::Json;
namespace ds::store::linuxapps {
namespace {
struct Distro { const char *id, *label, *image, *box; };
const Distro DISTROS[] = {{"debian", "Debian", "docker.io/library/debian:stable", "delay-debian"},
                          {"ubuntu", "Ubuntu", "docker.io/library/ubuntu:24.04", "delay-ubuntu"},
                          {"fedora", "Fedora", "registry.fedoraproject.org/fedora:latest", "delay-fedora"}};
const Distro *distro_of(const std::string &id) {
    for (auto &d : DISTROS) if (id == d.id) return &d;
    return nullptr;
}
// (package, name, summary, distributions without it); a name or summary that is Korean is translated
struct Cur { const char *pkg, *name, *summary, *no; bool tr_name; };
const Cur CURATED[] = {
    {"gimp", "GIMP", "사진 편집과 이미지 제작", "", false}, {"inkscape", "Inkscape", "벡터 그래픽 편집기", "", false},
    {"krita", "Krita", "디지털 페인팅 프로그램", "", false}, {"darktable", "darktable", "RAW 사진 현상과 관리", "", false},
    {"audacity", "Audacity", "소리 녹음과 편집", "", false}, {"kdenlive", "Kdenlive", "동영상 편집기", "", false},
    {"vlc", "VLC", "모든 동영상과 음악 재생", "fedora", false}, {"handbrake", "HandBrake", "동영상 변환", "fedora", false},
    {"obs-studio", "OBS Studio", "화면 녹화와 방송", "fedora", false}, {"blender", "Blender", "3D 모델링과 애니메이션", "", false},
    {"libreoffice", "LibreOffice", "문서, 표, 프레젠테이션", "", false}, {"evince", "문서 보기(Evince)", "PDF 문서 보기", "", true},
    {"okular", "Okular", "PDF와 전자책 보기", "", false}, {"xournalpp", "Xournal++", "손글씨 필기와 PDF 주석", "", false},
    {"scribus", "Scribus", "출판 편집 디자인", "", false}, {"filezilla", "FileZilla", "FTP 파일 전송", "", false},
    {"transmission-gtk", "Transmission", "토렌트 내려받기", "", false}, {"remmina", "Remmina", "원격 데스크톱 접속", "", false},
    {"meld", "Meld", "파일 비교와 병합", "", false}, {"geany", "Geany", "가벼운 코드 편집기", "", false},
    {"mousepad", "Mousepad", "간단한 텍스트 편집기", "", false}, {"galculator", "Galculator", "작은 계산기", "", false},
    {"gnome-calculator", "GNOME 계산기", "과학 계산기", "", true}, {"sqlitebrowser", "DB Browser for SQLite", "SQLite 데이터베이스 보기", "", false},
    {"gwenview", "Gwenview", "이미지 보기", "", false}, {"rhythmbox", "Rhythmbox", "음악 재생과 관리", "", false},
    {"shotwell", "Shotwell", "사진 관리", "", false}, {"kicad", "KiCad", "전자 회로 설계", "", false},
    {"gnucash", "GnuCash", "가계부와 회계", "", false}, {"pinta", "Pinta", "간단한 그림판", "fedora", false},
};
std::string state_path() { return sk::data_home() + "/delayos/linuxapps.json"; }
Json load() {
    bool ok = false;
    Json s = Json::parse(sk::read_file(state_path()), &ok);
    return ok && s.is_obj() ? s : Json::obj();
}
bool tools() { return sk::have("distrobox") && sk::have("podman"); }
// Podman's own record on disk (no podman process: asking it would start its pause process)
std::vector<std::string> box_names() {
    std::vector<std::string> names;
    glob_t g;
    std::string pat = sk::data_home() + "/containers/storage/*-containers/containers.json";
    // Python uses ~/.local/share here, not $XDG_DATA_HOME
    pat = sk::home() + "/.local/share/containers/storage/*-containers/containers.json";
    if (glob(pat.c_str(), 0, nullptr, &g) == 0) {
        for (size_t i = 0; i < g.gl_pathc; i++) {
            bool ok = false;
            Json j = Json::parse(sk::read_file(g.gl_pathv[i]), &ok);
            if (!ok || !j.is_arr()) continue;
            for (auto &c : j.items()) for (auto &n : c["names"].items()) names.push_back(n.str());
        }
    }
    globfree(&g);
    return names;
}
bool has(const std::vector<std::string> &v, const std::string &x) { return std::find(v.begin(), v.end(), x) != v.end(); }
} // namespace

Json status() {
    Json s = load();
    auto boxes = box_names();
    Json res = Json::obj({{"tools", tools()}, {"distros", Json::arr()}});
    Json &ds = *res.find("distros");
    for (auto &d : DISTROS) {
        Json apps = Json::arr();
        for (auto &kv : s[d.id]["apps"].fields()) {
            Json a = Json::obj({{"pkg", kv.first}});
            for (const char *k : {"name", "files", "when"}) if (kv.second.has(k)) a.set(k, kv.second[k]);
            apps.push(a);
        }
        ds.push(Json::obj({{"id", d.id}, {"label", d.label}, {"box", d.box}, {"exists", has(boxes, d.box)}, {"apps", apps}}));
    }
    return res;
}

Json catalog(const std::string &distro) {
    if (!distro_of(distro)) return Json::arr();
    Json have = load()[distro]["apps"];
    Json r = Json::arr();
    for (auto &c : CURATED) {
        if (distro == c.no) continue;
        r.push(Json::obj({{"pkg", c.pkg}, {"name", c.tr_name ? sk::tr(c.name) : std::string(c.name)}, {"summary", sk::tr(c.summary)},
                          {"installed", have.has(c.pkg)}, {"source", "curated"}}));
    }
    return r;
}

Json usage() {
    Json out = Json::obj({{"total", 0}, {"distros", Json::arr()}});
    auto boxes = box_names();
    if (boxes.empty() || !tools()) return out;
    std::map<std::string, long long> ctr, img;
    bool ok = false;
    Json j = Json::parse(sk::sh({"podman", "ps", "-a", "--size", "--format", "json"}, 30, {}, nullptr, true).out, &ok);
    if (ok && j.is_arr())
        for (auto &c : j.items()) {
            std::string n = c["Names"].is_arr() && c["Names"].size() ? c["Names"][(size_t)0].str() : "";
            ctr[n] = c["Size"]["rwSize"].i();
        }
    j = Json::parse(sk::sh({"podman", "images", "--format", "json"}, 30, {}, nullptr, true).out, &ok);
    if (ok && j.is_arr())
        for (auto &i : j.items()) for (auto &n : i["Names"].items()) img[n.str()] = i["Size"].i();
    long long total = 0;
    Json arr = Json::arr();
    auto tail = [](const std::string &s) {       // n.split("/")[-1].split(":")[0]
        std::string t = s.substr(s.rfind('/') == std::string::npos ? 0 : s.rfind('/') + 1);
        return t.substr(0, t.find(':'));
    };
    for (auto &d : DISTROS) {
        if (!has(boxes, d.box)) continue;
        long long i = img.count(d.image) ? img[d.image] : 0;
        if (!i) for (auto &kv : img) if (tail(kv.first) == tail(d.image)) { i = kv.second; break; }
        long long c = ctr.count(d.box) ? ctr[d.box] : 0;
        arr.push(Json::obj({{"id", d.id}, {"label", d.label}, {"image", i}, {"container", c}, {"total", i + c}}));
        total += i + c;
    }
    out.set("total", total);
    out.set("distros", arr);
    return out;
}

Json search(const std::string &distro, const std::string &q) {
    auto r = sk::sh({"delay-linuxapp", "search", distro, q}, 40);
    bool ok = false;
    Json j = Json::parse(r.out, &ok);
    return ok && j.is_arr() ? j : Json::arr();
}

std::vector<std::string> job_argv(const std::string &kind, const std::string &a, const std::string &b) {
    if (kind == "install-file") {
        std::string l = sk::lower(a);
        return {"delay-linuxapp", "install-file", a, sk::ends(l, ".rpm") ? "fedora" : (b.empty() ? "debian" : b)};
    }
    return {"delay-linuxapp", kind, a, b};
}

bool parse_progress(const std::string &line, int &pct, std::string &text) {
    if (!sk::starts(line, "@@ ")) return false;
    size_t i = 3;
    size_t s = i;
    while (i < line.size() && isdigit((unsigned char)line[i])) i++;
    if (i == s) return false;
    pct = atoi(line.substr(s, i - s).c_str());
    while (i < line.size() && line[i] == ' ') i++;
    text = line.substr(i);
    return true;
}
} // namespace ds::store::linuxapps
