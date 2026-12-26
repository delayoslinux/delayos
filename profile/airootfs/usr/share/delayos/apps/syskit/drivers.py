# 하는 일: 컴퓨터의 하드웨어를 알아내고 어떤 드라이버를 깔면 좋은지 골라 줘요.
# 부르는 곳: drivers/qml/main.qml, settings/qml/pages/Update.qml (sys.call로 불러요).
"""Hardware detection and driver recommendations (shared by Settings › 업데이트 및 드라이버 and the Drivers app).

lspci -nnk gives vendor:device ids and the kernel driver in use. For each device class we recommend the
packages a gaming install wants; whether they are installed is read from pacman's database (syskit.pacman_names).
"""
import re
from syskit import out, pacman_names
from i18n import tr

NV_OPEN_MIN = 0x1E00   # Turing and newer -> nvidia-open (device ids >= 0x1e00 are TU1xx+)
NV_580_MIN = 0x1300    # Maxwell/Pascal/Volta -> legacy 580xx branch


def _installed(pkgs):
    if not pkgs:
        return {}
    # 주의(성능): 이걸 바꾸면 느려져요 — pacman을 띄우지 않고 DB 폴더를 직접 읽어요(약 1ms 대 20~40ms).
    have = pacman_names()              # pacman's database read in-process (syskit), no pacman -Q
    return {p: p in have for p in pkgs}


def _delay_kernels():
    """The installed DelayOS kernels DelayOS builds NVIDIA modules for (generic and CPU-level builds)."""
    ks = sorted(n for n in pacman_names() if re.fullmatch(r"linux-delayos(-v3|-v4|-znver4|-znver5)?", n))
    return ks or ["linux-delayos"]


def _lspci():
    devs, cur = [], None
    for l in out(["lspci", "-nnk"], 10).splitlines():
        if l and not l[0].isspace():
            # lspci 한 줄 모양: "주소 종류 [클래스]: 이름 [제조사ID:기기ID]"
            m = re.match(r"(\S+) (.+?) \[([0-9a-f]{4})\]: (.+) \[([0-9a-f]{4}):([0-9a-f]{4})\]", l)
            if m:
                cur = {"slot": m.group(1), "cls": m.group(2), "clsId": m.group(3), "name": m.group(4),
                       "vendor": m.group(5), "device": m.group(6), "driver": ""}
                devs.append(cur)
            else:
                cur = None
        elif cur is not None and "Kernel driver in use:" in l:
            cur["driver"] = l.split(":", 1)[1].strip()
    return devs


def _short(name):
    name = re.sub(r"\(rev [0-9a-f]+\)", "", name)
    name = name.replace("Advanced Micro Devices, Inc. [AMD/ATI]", "AMD").replace("NVIDIA Corporation", "NVIDIA")
    name = name.replace("Intel Corporation", "Intel").replace("Realtek Semiconductor Co., Ltd.", "Realtek")
    name = name.replace("Broadcom Inc. and subsidiaries", "Broadcom").replace("Qualcomm Atheros", "Qualcomm")
    m = re.search(r"\[([^\]]+)\]\s*$", name.strip())
    if m and len(m.group(1)) > 3:
        vend = name.split(" ")[0]
        name = vend + " " + m.group(1)
    return name.strip()


def detect():
    res = []
    for d in _lspci():
        cid, ven, dev = d["clsId"], d["vendor"], int(d["device"], 16)
        item = {"slot": d["slot"], "name": _short(d["name"]), "driver": d["driver"] or tr("없음"),
                "kind": "", "icon": "", "packages": [], "note": "", "recommended": "", "action": ""}
        if cid.startswith("03"):  # display
            item["kind"] = tr("그래픽")
            item["icon"] = "video-display"
            if ven == "10de":
                if dev >= NV_OPEN_MIN:
                    # the module built with each DelayOS kernel ([delayos]) and the user space of its version;
                    # delay-gpu-setup installs them (and swaps a DKMS module of an older install for them)
                    item["packages"] = [k + "-nvidia-open" for k in _delay_kernels()] + [
                        "nvidia-utils", "lib32-nvidia-utils", "libva-nvidia-driver"]
                    item["recommended"] = tr("NVIDIA 독점 드라이버 (오픈 커널 모듈)")
                    item["action"] = "gpu-setup"
                elif dev >= NV_580_MIN:
                    # the 580 legacy branch, built with each DelayOS kernel like the open module ([delayos]);
                    # delay-gpu-setup installs it and swaps a conflicting nvidia-utils or AUR DKMS 580xx for it
                    # (a plain "install" would stop at the conflict)
                    item["packages"] = [k + "-nvidia-580xx" for k in _delay_kernels()] + [
                        "nvidia-580xx-utils", "lib32-nvidia-580xx-utils"]
                    item["recommended"] = tr("NVIDIA 580xx 레거시 드라이버")
                    item["action"] = "gpu-setup"
                else:
                    item["recommended"] = tr("오픈소스 nouveau 드라이버 (이 GPU는 최신 NVIDIA 드라이버를 지원하지 않습니다)")
                    item["packages"] = ["mesa", "vulkan-nouveau", "lib32-mesa"]
            elif ven == "1002":
                # no libva-mesa-driver: Arch merged it into mesa (24.2.7), a package of that name never
                # counts as installed and the row would ask to be installed for ever
                item["packages"] = ["mesa", "lib32-mesa", "vulkan-radeon", "lib32-vulkan-radeon"]
                item["recommended"] = tr("AMD 오픈소스 드라이버 (Mesa RADV)")
            elif ven == "8086":
                item["packages"] = ["mesa", "lib32-mesa", "vulkan-intel", "lib32-vulkan-intel", "intel-media-driver"]
                item["recommended"] = tr("Intel 오픈소스 드라이버 (Mesa ANV)")
            elif ven == "15ad":
                item["packages"] = ["mesa", "open-vm-tools"]
                item["recommended"] = tr("VMware 가상 그래픽 (SVGA)")
            elif ven == "1af4" or ven == "1234":
                item["packages"] = ["mesa"]
                item["recommended"] = tr("가상 머신 그래픽 (virtio)")
        elif cid == "0280":  # wireless
            item["kind"] = "Wi-Fi"
            item["icon"] = "network-wireless"
            if ven == "14e4" and d["driver"] in ("", "bcma-pci-bridge"):
                item["packages"] = ["broadcom-wl-dkms"]
                item["recommended"] = tr("Broadcom wl 드라이버")
            else:
                item["packages"] = ["linux-firmware"]
                item["recommended"] = tr("커널 내장 드라이버 + 펌웨어")
        elif cid == "0200":  # ethernet
            item["kind"] = tr("이더넷")
            item["icon"] = "network-wired"
            # RTL8125/8126 too: the kernel's r8169 drives them, and r8125-dkms is in no repository
            # (the "Install" button could only fail with "target not found")
            item["recommended"] = tr("커널 내장 드라이버")
        elif cid in ("0403", "0401"):
            item["kind"] = tr("오디오")
            item["icon"] = "audio-card"
            item["packages"] = ["sof-firmware", "alsa-firmware"] if ven == "8086" else []
            item["recommended"] = tr("PipeWire + 커널 내장 드라이버")
        else:
            continue
        res.append(item)
    # gaming extras that apply to every machine
    extras = {"slot": "extra", "name": tr("게임 런타임"), "kind": tr("게임"), "icon": "input-gaming",
              "driver": tr("Vulkan / 32비트 라이브러리"), "packages": ["vulkan-icd-loader", "lib32-vulkan-icd-loader", "gamemode", "lib32-gamemode"],
              "recommended": tr("Steam과 Proton 게임에 필요한 Vulkan·GameMode 구성 요소"), "note": "", "action": ""}
    res.append(extras)
    allp = sorted({p for r in res for p in r["packages"]})
    inst = _installed(allp)
    for r in res:
        missing = [p for p in r["packages"] if not inst.get(p)]
        r["missing"] = missing
        r["ok"] = not missing
    return res
