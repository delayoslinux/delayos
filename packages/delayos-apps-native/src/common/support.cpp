// 하는 일: '앱 지원' 선택을 읽고 써요 (syskit/pkgs.py 의 support / set_support / support_add / online). support.h 참고.
// 부르는 곳: welcome/main.cpp, settings/sb/appstatus.cpp.
#include "support.h"
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <algorithm>
#include <cerrno>
#include <set>

namespace sk::support {
const char *const KEYS[4] = {"Windows", "Android", "Linux", "Mac"};

std::vector<std::string> pkgs_of(const std::string &kind) {
    if (kind == "Windows") return {"wine-staging", "wine-mono", "wine-gecko", "winetricks"};
    if (kind == "Android") return {"waydroid", "waydroid-helper", "waydroid-script-git", "python-pyclip"};
    if (kind == "Linux") return {"distrobox", "podman", "fuse-overlayfs"};
    return {};
}

Json status() {
    std::vector<std::string> argv{"pacman", "-Qq"};
    for (auto k : KEYS) for (auto &p : pkgs_of(k)) argv.push_back(p);
    std::set<std::string> have;
    for (auto &n : split_ws(sh(argv, 10).out)) have.insert(n);
    Json res = Json::obj();
    for (auto k : KEYS) {
        auto pk = pkgs_of(k);
        std::string v = kread("delayosrc", "AppChoice", k, "");
        Json inst = Json::arr();
        for (auto &p : pk) if (have.count(p)) inst.push(p);
        res.set(k, Json::obj({{"chosen", v != "false"}, {"asked", !v.empty()}, {"installed", inst},
                              {"present", !pk.empty() && have.count(pk[0]) > 0}}));
    }
    return res;
}

// the Start menu entries of a support (SUPPORT_APPS): hidden through a copy in ~/.local/share/applications
static void hide_entries(const std::string &kind, bool on) {
    if (kind != "Android") return;
    const std::string app = "org.delayos.AndroidApps.desktop", appdir = data_home() + "/applications", mine = appdir + "/" + app;
    if (on) {
        // only the copy this function made (it says so) goes; one the person made stays
        std::string s;
        if (read_file(mine, s) && s.find("X-DelayOS-HiddenBy=delay-welcome") != std::string::npos) unlink(mine.c_str());
        return;
    }
    std::string src;
    if (!read_file("/usr/share/applications/" + app, src) || src.find("[Desktop Entry]") == std::string::npos) return;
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

Json set(const Json &choice) {
    for (auto k : KEYS) {
        bool on = choice.has(k) ? choice[k].truthy() : true;
        sh({"kwriteconfig6", "--file", "delayosrc", "--group", "AppChoice", "--key", k, on ? "true" : "false"});
        hide_entries(k, on);
    }
    sh({"kbuildsycoca6"}, 60);
    return Json::obj({{"ok", true}});
}

Json add(const std::string &kind) {
    if (std::none_of(std::begin(KEYS), std::end(KEYS), [&](const char *k) { return kind == k; }) ||
        kread("delayosrc", "AppChoice", kind, "") != "false")
        return Json::obj({{"ok", true}});
    Json choice = Json::obj();
    for (auto k : KEYS) choice.set(k, std::string(k) == kind || kread("delayosrc", "AppChoice", k, "") != "false");
    return set(choice);
}

bool online() {
    addrinfo hints{}, *res = nullptr;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo("dl.flathub.org", "443", &hints, &res) != 0 || !res) return false;
    bool ok = false;
    for (addrinfo *a = res; a && !ok; a = a->ai_next) {
        int fd = socket(a->ai_family, a->ai_socktype | SOCK_NONBLOCK | SOCK_CLOEXEC, a->ai_protocol);
        if (fd < 0) continue;
        if (connect(fd, a->ai_addr, a->ai_addrlen) == 0) ok = true;
        else if (errno == EINPROGRESS) {
            pollfd p{fd, POLLOUT, 0};
            int err = 0;
            socklen_t l = sizeof err;
            if (poll(&p, 1, 2000) == 1 && getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &l) == 0 && err == 0) ok = true;
        }
        close(fd);
    }
    freeaddrinfo(res);
    return ok;
}
} // namespace sk::support
