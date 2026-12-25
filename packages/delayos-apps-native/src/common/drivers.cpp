// 하는 일: 컴퓨터의 하드웨어(lspci)를 알아내고 어떤 드라이버 패키지를 깔면 좋은지 골라 줘요.
// 부르는 곳: 설정 sb/updates.cpp (drivers.detect), 드라이버 앱. Port of syskit/drivers.py (같은 결과).
#include "drivers.h"
#include <regex>

namespace sk::drivers {
namespace {
constexpr int NV_OPEN_MIN = 0x1E00;   // Turing and newer -> nvidia-open
constexpr int NV_580_MIN = 0x1300;    // Maxwell/Pascal/Volta -> legacy 580xx branch

// the installed DelayOS kernels DelayOS builds NVIDIA modules for
std::vector<std::string> delay_kernels(const std::set<std::string> &names) {
    static const std::regex re("linux-delayos(-v3|-v4|-znver4|-znver5)?");
    std::vector<std::string> ks;
    for (auto &n : names) if (std::regex_match(n, re)) ks.push_back(n);
    if (ks.empty()) ks.push_back("linux-delayos");
    return ks;   // std::set is sorted already
}

struct Dev { std::string slot, cls, cls_id, name, vendor, device, driver; };

std::vector<Dev> lspci() {
    // "address class [cccc]: name [vvvv:dddd]"
    static const std::regex re(R"(^(\S+) (.+?) \[([0-9a-f]{4})\]: (.+) \[([0-9a-f]{4}):([0-9a-f]{4})\])");
    std::vector<Dev> devs;
    bool cur = false;
    for (auto &l : lines(sh({"lspci", "-nnk"}, 10).out)) {
        if (!l.empty() && !isspace((unsigned char)l[0])) {
            std::smatch m;
            if (std::regex_search(l, m, re)) { devs.push_back({m[1], m[2], m[3], m[4], m[5], m[6], ""}); cur = true; }
            else cur = false;
        } else if (cur && contains(l, "Kernel driver in use:")) {
            devs.back().driver = strip(l.substr(l.find(':') + 1));
        }
    }
    return devs;
}

std::string short_name(std::string name) {
    static const std::regex rev(R"(\(rev [0-9a-f]+\))"), br(R"(\[([^\]]+)\]\s*$)");
    name = std::regex_replace(name, rev, "");
    name = replace_all(name, "Advanced Micro Devices, Inc. [AMD/ATI]", "AMD");
    name = replace_all(name, "NVIDIA Corporation", "NVIDIA");
    name = replace_all(name, "Intel Corporation", "Intel");
    name = replace_all(name, "Realtek Semiconductor Co., Ltd.", "Realtek");
    name = replace_all(name, "Broadcom Inc. and subsidiaries", "Broadcom");
    name = replace_all(name, "Qualcomm Atheros", "Qualcomm");
    std::string st = strip(name);
    std::smatch m;
    if (std::regex_search(st, m, br) && m[1].length() > 3) name = name.substr(0, name.find(' ')) + " " + m[1].str();
    return strip(name);
}

Json strs(const std::vector<std::string> &v) { return Json::strs(v); }
} // namespace

Json detect() {
    std::vector<Json> items;
    auto names = pacman_names();
    for (auto &d : lspci()) {
        const std::string &cid = d.cls_id, &ven = d.vendor;
        int dev = int(strtol(d.device.c_str(), nullptr, 16));
        std::string kind, icon, rec, action;
        std::vector<std::string> pk;
        if (starts(cid, "03")) {
            kind = tr("그래픽");
            icon = "video-display";
            if (ven == "10de") {
                if (dev >= NV_OPEN_MIN) {
                    for (auto &k : delay_kernels(names)) pk.push_back(k + "-nvidia-open");
                    pk.insert(pk.end(), {"nvidia-utils", "lib32-nvidia-utils", "libva-nvidia-driver"});
                    rec = tr("NVIDIA 독점 드라이버 (오픈 커널 모듈)");
                    action = "gpu-setup";
                } else if (dev >= NV_580_MIN) {
                    for (auto &k : delay_kernels(names)) pk.push_back(k + "-nvidia-580xx");
                    pk.insert(pk.end(), {"nvidia-580xx-utils", "lib32-nvidia-580xx-utils"});
                    rec = tr("NVIDIA 580xx 레거시 드라이버");
                    action = "gpu-setup";
                } else {
                    rec = tr("오픈소스 nouveau 드라이버 (이 GPU는 최신 NVIDIA 드라이버를 지원하지 않습니다)");
                    pk = {"mesa", "vulkan-nouveau", "lib32-mesa"};
                }
            } else if (ven == "1002") {
                // 주의: libva-mesa-driver 를 넣지 마세요. Arch 가 mesa 에 합쳐서(24.2.7) 그 이름의 패키지는 없어요.
                // no libva-mesa-driver: it never counts as installed and the row would ask to be installed for ever
                pk = {"mesa", "lib32-mesa", "vulkan-radeon", "lib32-vulkan-radeon"};
                rec = tr("AMD 오픈소스 드라이버 (Mesa RADV)");
            } else if (ven == "8086") {
                pk = {"mesa", "lib32-mesa", "vulkan-intel", "lib32-vulkan-intel", "intel-media-driver"};
                rec = tr("Intel 오픈소스 드라이버 (Mesa ANV)");
            } else if (ven == "15ad") {
                pk = {"mesa", "open-vm-tools"};
                rec = tr("VMware 가상 그래픽 (SVGA)");
            } else if (ven == "1af4" || ven == "1234") {
                pk = {"mesa"};
                rec = tr("가상 머신 그래픽 (virtio)");
            }
        } else if (cid == "0280") {
            kind = "Wi-Fi";
            icon = "network-wireless";
            if (ven == "14e4" && (d.driver.empty() || d.driver == "bcma-pci-bridge")) { pk = {"broadcom-wl-dkms"}; rec = tr("Broadcom wl 드라이버"); }
            else { pk = {"linux-firmware"}; rec = tr("커널 내장 드라이버 + 펌웨어"); }
        } else if (cid == "0200") {
            kind = tr("이더넷");
            icon = "network-wired";
            // RTL8125/8126 too: the kernel's r8169 drives them, and r8125-dkms is in no repository
            // (the "Install" button could only fail with "target not found")
            rec = tr("커널 내장 드라이버");
        } else if (cid == "0403" || cid == "0401") {
            kind = tr("오디오");
            icon = "audio-card";
            if (ven == "8086") pk = {"sof-firmware", "alsa-firmware"};
            rec = tr("PipeWire + 커널 내장 드라이버");
        } else continue;
        items.push_back(Json::obj({{"slot", d.slot}, {"name", short_name(d.name)}, {"driver", d.driver.empty() ? tr("없음") : d.driver},
                            {"kind", kind}, {"icon", icon}, {"packages", strs(pk)}, {"note", ""}, {"recommended", rec}, {"action", action}}));
    }
    // gaming extras that apply to every machine
    items.push_back(Json::obj({{"slot", "extra"}, {"name", tr("게임 런타임")}, {"kind", tr("게임")}, {"icon", "input-gaming"},
                        {"driver", tr("Vulkan / 32비트 라이브러리")},
                        {"packages", strs({"vulkan-icd-loader", "lib32-vulkan-icd-loader", "gamemode", "lib32-gamemode"})},
                        {"recommended", tr("Steam과 Proton 게임에 필요한 Vulkan·GameMode 구성 요소")}, {"note", ""}, {"action", ""}}));
    Json res = Json::arr();
    for (Json &r : items) {
        std::vector<std::string> missing;
        for (size_t k = 0; k < r["packages"].size(); k++) if (!names.count(r["packages"][k].s())) missing.push_back(r["packages"][k].s());
        r.set("missing", strs(missing));
        r.set("ok", missing.empty());
        res.push(std::move(r));
    }
    return res;
}
} // namespace sk::drivers
