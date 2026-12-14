// 하는 일: 설정 › 시스템 › 정보 › 자세한 하드웨어 정보 페이지예요. 프로세서, 메모리, 그래픽, 저장 장치, 마더보드, PCI·USB 장치,
//          온도·팬 센서를 보여 주고, 요약을 클립보드로 복사해요.
// 부르는 곳: 정보 페이지의 "자세한 하드웨어 정보" (registry id hwinfo). 뒷단: sb/hwinfo.cpp. Port of HardwareInfo.qml.
#include <cmath>
#include "../widgets.h"
#include "core/loop.h"
#include "wl/wl.h"

namespace ds::settings {
namespace {
using namespace ds::ui;

std::string R(const std::string &f, std::initializer_list<std::string> a) {   // qsTr("..%1..%2").arg()
    std::string s = f;
    int n = 1;
    for (auto &x : a) s = sk::replace_all(s, "%" + std::to_string(n++), x);
    return s;
}
std::string num(long long v) { return std::to_string(v); }

class HwPage : public Page {
public:
    Json h, vk = Json::arr(), sens = Json::arr();
    Button *copy = nullptr;
    Expander *ecpu, *emem, *egpu, *edisk, *eboard, *epci, *eusb;
    Label *nosens = nullptr;
    Box *sensbox = nullptr;
    std::vector<Expander *> chips;
    std::vector<std::vector<Label *>> chipvals;
    int timer = -1;
    bool showing = false;

    ~HwPage() override { if (timer >= 0) Loop::get().cancel(timer); }

    static std::string mhz(long long v) {
        if (v >= 1000) { char b[32]; snprintf(b, sizeof b, "%.2f GHz", v / 1000.0); return b; }
        return num(v) + " MHz";
    }
    std::string cache_text() const {
        std::vector<std::string> v;
        for (auto &c : h["cpu"]["cache"].items())
            v.push_back(c["name"].str() + " " + c["total"].str() +
                        (c["count"].i() > 1 ? " (" + num(c["count"].i()) + " × " + c["each"].str() + ")" : ""));
        return sk::join(v, ", ");
    }
    // DMI names an empty-label slot "RAM slot #0": shown as "메모리 슬롯 0"
    static std::string slot_name(std::string s) {
        if (s.rfind("RAM slot #", 0) == 0) return tr("메모리 슬롯") + " " + s.substr(10);
        return s;
    }
    static std::string slot_text(const Json &s) {
        if (s["empty"].truthy()) return tr("비어 있음");
        std::vector<std::string> v;
        for (std::string x : {s["size"].str(), s["type"].str(), s["speed"].str().empty() ? "" : s["speed"].str() + " MT/s",
                              s["form"].str(), s["maker"].str(), s["part"].str()})
            if (!x.empty() && x != "Unknown") v.push_back(x);
        return sk::join(v, " · ");
    }
    static std::string sensor_text(const Json &it) {
        if (it["kind"].str() == "fan") return num(it["value"].i()) + " RPM";
        char b[32];
        snprintf(b, sizeof b, "%.1f °C", it["value"].d());
        std::string s = b;
        if (it["crit"].i()) s += "  (" + R(tr("위험 %1 °C"), {num(it["crit"].i())}) + ")";
        return s;
    }
    static std::string usb_class(const std::string &c) {
        static const std::pair<const char *, const char *> m[] = {
            {"01", "오디오"}, {"02", "통신"}, {"03", "입력 장치"}, {"06", "이미지"}, {"07", "프린터"}, {"08", "저장 장치"},
            {"09", "허브"}, {"0a", "통신"}, {"0b", "스마트 카드"}, {"0e", "카메라"}, {"e0", "무선"}};
        for (auto &[k, v] : m) if (c == k) return tr(v);
        return "";
    }

    void line(Expander *e, const std::string &k, const std::string &v, float indent = 48) {
        if (!v.empty()) info_line(e->body, k, v, indent);
    }

    void build(Box *b) override {
        auto *top = b->add<Box>(Box::Row, 12);
        top->pad[2] = 8;
        auto *t = top->add<Label>(tr("이 PC의 부품과 연결된 장치입니다. 문의할 때 '복사'로 붙여 넣을 수 있습니다."), 12);
        t->tone = Tone::Secondary; t->wrap = true; t->stretch = 1; t->valign = Align::Center;
        copy = top->add<Button>(tr("복사"), [this] { copy_all(); });
        copy->set_enabled(false);
        copy->valign = Align::Center;
        auto ex = [&](const char *k, const char *icon, const char *title, bool open = true) {
            auto *e = b->add<Expander>(tr(title), "", icon, open);
            key(e->head, k);
            return e;
        };
        ecpu = ex("hw-cpu", "cpu", "프로세서");
        b->add<Spacer>(4, 0);
        emem = ex("hw-mem", "media-flash", "메모리");
        b->add<Spacer>(4, 0);
        egpu = ex("hw-gpu", "video-display", "그래픽");
        b->add<Spacer>(4, 0);
        edisk = ex("hw-disk", "drive-harddisk", "저장 장치");
        b->add<Spacer>(4, 0);
        eboard = ex("hw-board", "computer", "마더보드 및 펌웨어", false);
        b->add<Spacer>(4, 0);
        epci = ex("hw-pci", "view-list-details", "PCI 장치", false);
        b->add<Spacer>(4, 0);
        eusb = ex("hw-usb", "drive-removable-media-usb", "USB 장치", false);
        b->add<SectionHeader>(tr("센서"));
        nosens = b->add<Label>(tr("읽을 수 있는 온도·팬 센서가 없습니다."), 12);
        nosens->tone = Tone::Secondary;
        sensbox = b->add<Box>(Box::Column, 4);
    }

    void shown() override {
        showing = true;
        ctx->call("hwinfo.summary", Json::arr(), guard([this](const Json &r) {
            if (r.has("error")) return;
            h = r;
            fill();
            if (vk.size() == 0)   // vulkaninfo loads every driver: once, after the rest is on screen
                ctx->call("hwinfo.vulkan", Json::arr(), guard([this](const Json &v) {
                    if (v.has("error")) return;
                    vk = v["devices"];
                    fill_gpu();
                }));
        }));
        load_sensors();
    }
    void hidden() override { showing = false; if (timer >= 0) { Loop::get().cancel(timer); timer = -1; } }

    void load_sensors() {
        ctx->call("hwinfo.sensors", Json::arr(), guard([this](const Json &r) {
            if (r.has("error")) return;
            sens = r;
            fill_sensors();
            if (timer >= 0) Loop::get().cancel(timer);
            timer = -1;
            // every 2 s while this page is shown and there is something to read
            if (sens.size() && showing)
                timer = Loop::get().after(2000, guard([this] { timer = -1; load_sensors(); }));
        }));
    }

    void fill() {
        const Json &c = h["cpu"], &m = h["mem"], &bd = h["board"];
        copy->set_enabled(h.has("cpu"));
        ecpu->body->clear();
        ecpu->head->set_subtitle(c["model"].str());
        line(ecpu, tr("코어"), c["threads"].i() ? R(tr("%1코어 %2스레드"), {num(c["cores"].i()), num(c["threads"].i())}) +
                                (c["sockets"].i() > 1 ? " · " + R(tr("CPU %1개"), {num(c["sockets"].i())}) : "") : "");
        line(ecpu, tr("클럭"), c["maxMHz"].i() ? mhz(c["minMHz"].i()) + " – " + mhz(c["maxMHz"].i()) : "");
        line(ecpu, tr("캐시"), cache_text());
        std::vector<std::string> ext;
        for (auto &e : c["ext"].items()) ext.push_back(e.str());
        line(ecpu, tr("명령어 확장"), sk::join(ext, ", ") + (c["level"].str().empty() ? "" : "  ·  " + c["level"].str()));
        line(ecpu, tr("가상화"), c["virt"].str());
        line(ecpu, tr("주파수 드라이버"), c["driver"].str().empty() ? "" : c["driver"].str() + (c["governor"].str().empty() ? "" : " · " + c["governor"].str()));
        line(ecpu, tr("마이크로코드"), c["microcode"].str());

        emem->body->clear();
        emem->head->set_subtitle(m["total"].str().empty() ? "" : R(tr("%1 설치됨"), {m["total"].str()}));
        line(emem, tr("사용 가능"), m["avail"].str());
        line(emem, tr("스왑"), m["swap"].str());
        line(emem, tr("최대 용량"), m["maxCap"].str());
        for (auto &s : m["slots"].items()) line(emem, slot_name(s["slot"].str()), slot_text(s));
        line(emem, tr("메모리 슬롯"), m["slots"].size() == 0 && !m["total"].str().empty() ? tr("이 PC는 슬롯 정보를 알려 주지 않습니다") : "");
        // "%1개" is translated as Notepad's "%1 results": the bare number outside Korean
        line(emem, tr("빈 슬롯"), m["emptySlots"].i() > 0 ? (sk::korean() ? R(tr("%1개"), {num(m["emptySlots"].i())}) : num(m["emptySlots"].i())) : "");

        fill_gpu();

        edisk->body->clear();
        edisk->head->set_subtitle(R(tr("디스크 %1개"), {num((long long)h["disks"].size())}));
        for (auto &d : h["disks"].items())
            line(edisk, d["name"].str(), (d["model"].str().empty() ? tr("이름 없음") : d["model"].str()) + " · " + d["size"].str() + " · " +
                                         d["kind"].str() + (d["removable"].truthy() ? " · " + tr("이동식") : ""));

        eboard->body->clear();
        std::string mb = sk::strip(bd["board_vendor"].str() + " " + bd["board_name"].str());
        eboard->head->set_subtitle(mb);
        line(eboard, tr("제조사"), bd["sys_vendor"].str());
        line(eboard, tr("모델"), bd["product_name"].str());
        line(eboard, tr("마더보드"), mb);
        line(eboard, "BIOS", bd["bios_version"].str().empty() ? "" : bd["bios_vendor"].str() + " " + bd["bios_version"].str() + " (" + bd["bios_date"].str() + ")");
        line(eboard, tr("부팅 방식"), h.has("cpu") ? (h["efi"].truthy() ? "UEFI" : tr("레거시 BIOS")) : "");

        epci->body->clear();
        epci->head->set_subtitle(R(tr("장치 %1개"), {num((long long)h["pci"].size())}));
        for (auto &d : h["pci"].items())
            line(epci, d["cls"].str(), d["vendor"].str() + " " + d["device"].str() + (d["driver"].str().empty() ? "" : "  [" + d["driver"].str() + "]"), 0);

        eusb->body->clear();
        long long nu = 0;
        for (auto &u : h["usb"].items()) {
            if (u["root"].truthy()) continue;
            nu++;
            std::string k = usb_class(u["cls"].str());
            line(eusb, k.empty() ? u["id"].str() : k,
                 u["name"].str() + "  (" + u["id"].str() + (u["speed"].str().empty() ? "" : " · " + u["speed"].str() + " Mb/s") + ")", 0);
        }
        eusb->head->set_subtitle(R(tr("장치 %1개"), {num(nu)}));
        ctx->window()->request_layout();
    }

    void fill_gpu() {
        egpu->body->clear();
        std::vector<std::string> names;
        for (auto &g : h["gpus"].items()) {
            names.push_back(g["name"].str());
            line(egpu, g["boot"].truthy() ? tr("주 그래픽") : tr("그래픽"),
                 g["name"].str() + "\n" + tr("드라이버: ") + (g["driver"].str().empty() ? tr("없음") : g["driver"].str()) +
                     (g["vram"].str().empty() ? "" : " · VRAM " + g["vram"].str()));
        }
        egpu->head->set_subtitle(sk::join(names, ", "));
        for (auto &v : vk.items())
            line(egpu, "Vulkan " + v["apiVersion"].str(), v["deviceName"].str() + "\n" + v["driverName"].str() + " " + v["driverInfo"].str());
        ctx->window()->request_layout();
    }

    // rows follow the number of chips and readings; a new reading only changes texts
    void fill_sensors() {
        nosens->set_visible(sens.size() == 0);
        bool same = chips.size() == sens.size();
        for (size_t i = 0; same && i < sens.size(); i++) same = chipvals[i].size() == sens[i]["items"].size();
        if (!same) {
            sensbox->clear();
            chips.clear();
            chipvals.clear();
            for (auto &s : sens.items()) {
                auto *e = sensbox->add<Expander>(s["chip"].str(), "", "temperature-normal");
                chips.push_back(e);
                chipvals.emplace_back();
                for (auto &it : s["items"].items()) chipvals.back().push_back(info_line(e->body, it["label"].str(), ""));
            }
            ctx->window()->request_layout();
        }
        for (size_t i = 0; i < sens.size(); i++) {
            const Json &its = sens[i]["items"];
            chips[i]->head->set_title(sens[i]["chip"].str());
            chips[i]->head->set_subtitle(its.size() ? its[size_t{0}]["label"].str() + " " + sensor_text(its[size_t{0}]) : "");
            for (size_t k = 0; k < its.size(); k++) chipvals[i][k]->set_text(sensor_text(its[k]));
        }
    }

    void copy_all() {
        const Json &c = h["cpu"], &m = h["mem"], &b = h["board"];
        std::vector<std::string> L;
        L.push_back(tr("[프로세서]"));
        L.push_back(c["model"].str() + " · " + R(tr("%1코어 %2스레드"), {num(c["cores"].i()), num(c["threads"].i())}) +
                    (c["maxMHz"].i() ? " · " + tr("최대 ") + mhz(c["maxMHz"].i()) : ""));
        if (!cache_text().empty()) L.push_back(tr("캐시: ") + cache_text());
        L.insert(L.end(), {"", tr("[메모리]"), tr("설치된 메모리: ") + m["total"].str()});
        for (auto &s : m["slots"].items()) L.push_back(slot_name(s["slot"].str()) + ": " + slot_text(s));
        L.insert(L.end(), {"", tr("[그래픽]")});
        for (auto &g : h["gpus"].items())
            L.push_back(g["name"].str() + (g["driver"].str().empty() ? "" : " (" + g["driver"].str() + ")") + (g["vram"].str().empty() ? "" : " · " + g["vram"].str()));
        for (auto &v : vk.items())
            L.push_back("Vulkan " + v["apiVersion"].str() + " · " + v["deviceName"].str() + " · " + v["driverName"].str() + " " + v["driverInfo"].str());
        L.insert(L.end(), {"", tr("[저장 장치]")});
        for (auto &d : h["disks"].items()) L.push_back(d["name"].str() + ": " + d["model"].str() + " · " + d["size"].str() + " · " + d["kind"].str());
        L.insert(L.end(), {"", tr("[마더보드]"), b["board_vendor"].str() + " " + b["board_name"].str(),
                           "BIOS: " + b["bios_vendor"].str() + " " + b["bios_version"].str() + " (" + b["bios_date"].str() + ")"});
        L.insert(L.end(), {"", tr("[PCI 장치]")});
        for (auto &d : h["pci"].items())
            L.push_back(d["slot"].str() + " " + d["cls"].str() + ": " + d["vendor"].str() + " " + d["device"].str() + (d["driver"].str().empty() ? "" : " [" + d["driver"].str() + "]"));
        L.insert(L.end(), {"", tr("[USB 장치]")});
        for (auto &u : h["usb"].items()) if (!u["root"].truthy()) L.push_back(u["id"].str() + " " + u["name"].str());
        if (sens.size()) {
            L.insert(L.end(), {"", tr("[센서]")});
            for (auto &s : sens.items())
                for (auto &it : s["items"].items()) L.push_back(s["chip"].str() + " " + it["label"].str() + ": " + sensor_text(it));
        }
        Wl::get().set_clipboard(sk::join(L, "\n"));
        ctx->toast(tr("클립보드에 복사했습니다"));
    }
};
} // namespace
DS_SETTINGS_PAGE("hwinfo", HwPage);
} // namespace ds::settings
