// 하는 일: 설정 › 시스템 › 정보 페이지예요. PC 이름, 프로세서, 메모리, 그래픽, DelayOS 버전을 보여 주고 복사해요.
// 부르는 곳: app.cpp 가 registry id "about" 으로 만들어요. 뒷단: sb/system.cpp (system.summary). Port of About.qml.
#include "../widgets.h"
#include "../s5util.h"
#include "../components.h"
#include "ui/edit.h"
#include <unistd.h>
#include "wl/wl.h"

namespace ds::settings {
namespace {
using namespace ds::ui;

// the DelayOS logo, 48 px (drawn from the file: Icon takes names)
class Logo : public Widget {
public:
    Logo() { fixed_w = fixed_h = 48; }
    void paint(Canvas &c, const Rect &) override { draw_icon(c, "/usr/share/delayos/logo/delayos.svg", rect); }
};

class AboutPage : public Page {
public:
    Label *host = nullptr, *model = nullptr;
    std::string ram_inst;   // hwinfo.memory total, "" until it answered
    Label *v_name, *v_cpu, *v_ram, *v_gpu, *v_disk, *v_arch, *v_sb, *v_ed, *v_ver, *v_kern, *v_desk, *v_qt, *v_up;
    Json i;

    // PC rename, here on the page (it used to jump to the 시스템 page and open the dialog behind it)
    bool busy_ = false;
    void open_rename(const std::string *init = nullptr, const std::string &err = "") {
        if (busy_) return;
        auto *f = new TextField("", {});
        f->fixed_h = 34;
        f->set_text(init ? *init : i["hostname"].str());
        f->select_all();
        auto acc = std::make_shared<Dialog *>(nullptr);
        f->submitted = [acc] { if (*acc) (*acc)->finish(0); };
        *acc = Dialog::open(ctx->window(), tr("PC 이름 바꾸기"),
                            err.empty() ? tr("문자, 숫자, 하이픈(-)을 사용할 수 있습니다. 네트워크에서 이 이름으로 보입니다.") : err,
                            {tr("이름 바꾸기"), tr("취소")},
                            guard([this, f, acc](int k) { *acc = nullptr; if (k == 0) accept(f->text()); }), 0, 1, f);
        ctx->window()->set_focus(f, true);
    }
    void accept(const std::string &raw) {
        std::string t = sk::strip(raw), n;
        for (size_t k = 0; k < t.size();) {
            unsigned char c = (unsigned char)t[k];
            size_t len = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
            n += (len == 1 && (isalnum(c) || c == '-')) ? char(c) : '-';
            k += len;
        }
        size_t a = n.find_first_not_of('-'), z = n.find_last_not_of('-');
        n = a == std::string::npos ? "" : n.substr(a, z - a + 1);
        if (n.size() > 63) n.resize(63);
        if (n.empty()) { open_rename(&raw, tr("영문, 숫자, 하이픈(-)만 쓸 수 있습니다")); return; }
        busy_ = true;
        ctx->call("system.rename", Json::arr({n}), guard([this, n](const Json &r) {
            busy_ = false;
            if (r["ok"].truthy()) { i.set("hostname", n); host->set_text(n); v_name->set_text(n); ctx->toast(tr("PC 이름을 바꿨습니다"), ""); }
            else ctx->toast(tr("PC 이름을 바꾸지 못했습니다"), "g:cross");
        }));
    }

    void build(Box *b) override {
        auto *head = b->add<Box>(Box::Row, 16);
        head->pad[2] = 10;
        head->valign = Align::Center;
        if (access("/usr/share/delayos/logo/delayos.svg", R_OK) == 0) {
            head->add<Logo>();
        }
        auto *col = head->add<Box>(Box::Column, 2);
        col->valign = Align::Center;
        col->stretch = 1;
        host = col->add<Label>("", 20, Weight::SemiBold);
        model = col->add<Label>("", 13);
        model->tone = Tone::Secondary;
        auto *rn = head->add<Button>(tr("이름 바꾸기"), [this] { open_rename(); });
        rn->valign = Align::Center;

        auto *dev = b->add<Expander>(tr("장치 사양"), "", "computer");
        dev->head->set_control(new Button(tr("복사"), [this] { copy_all(); }));
        v_name = info_line(dev->body, tr("장치 이름"));
        v_cpu = info_line(dev->body, tr("프로세서"));
        v_ram = info_line(dev->body, tr("설치된 RAM"));
        v_gpu = info_line(dev->body, tr("그래픽"));
        v_disk = info_line(dev->body, tr("저장소"));
        v_arch = info_line(dev->body, tr("시스템 종류"));
        v_sb = info_line(dev->body, tr("보안 부팅"));
        b->add<Spacer>(4, 0);
        auto *os = b->add<Expander>(tr("DelayOS 사양"), "", "help-about");
        v_ed = info_line(os->body, tr("에디션"), "DelayOS");
        v_ver = info_line(os->body, tr("버전"));
        v_kern = info_line(os->body, tr("커널"));
        v_desk = info_line(os->body, tr("데스크톱"));
        v_qt = info_line(os->body, "Qt");
        v_up = info_line(os->body, tr("가동 시간"));
        b->add<SectionHeader>(tr("관련 설정"));
        auto *u = b->add<SettingsRow>(tr("업데이트 및 드라이버"));
        u->set_card(true);
        u->set_subtitle_lines(2);
        u->tile_icon = s5::tint_name("view-refresh"); u->chevron = true; u->clicked = [this] { ctx->navigate("update"); };
        auto *h = b->add<SettingsRow>(tr("자세한 하드웨어 정보"), tr("PCI, USB, 메모리 및 센서"));
        h->set_card(true);
        h->set_subtitle_lines(2);
        h->tile_icon = s5::tint_name("computer"); h->chevron = true; h->clicked = [this] { ctx->navigate("hwinfo"); };
    }

    std::string gpus(const char *sep) const {
        std::vector<std::string> v;
        for (size_t k = 0; k < i["gpus"].size(); k++) v.push_back(i["gpus"][k].str());
        return sk::join(v, sep);
    }

    void shown() override {
        ctx->call("system.summary", Json::arr(), guard([this](const Json &r) {
            if (r.has("error")) return;
            i = r;
            host->set_text(i["hostname"].str());
            model->set_text(i["model"].str());
            v_name->set_text(i["hostname"].str());
            long long cores = i["cores"].i();
            v_cpu->set_text(i["cpu"].str() + (cores ? "  ·  " + sk::replace_all(tr("%1스레드"), "%1", std::to_string(cores)) : ""));
            if (!ram_inst.empty()) i.set("ram", ram_inst);
            v_ram->set_text(i["ram"].str());
            v_gpu->set_text(gpus("\n"));
            v_disk->set_text(i["disk"].str().empty() ? "" : i["disk"].str() + " (" + i["diskUsed"].str() + tr(" 사용 중)"));
            std::string arch = i["arch"].str();
            v_arch->set_text(arch == "x86_64" ? tr("64비트 운영 체제, x64 기반 프로세서") : arch);
            v_sb->set_text(i["secureBoot"].str());
            v_ed->set_text(i["os"].str().empty() ? "DelayOS" : i["os"].str());
            v_ver->set_text(i["osVersion"].str());
            v_kern->set_text(i["kernel"].str());
            v_desk->set_text(access((std::string(getenv("HOME") ? getenv("HOME") : "") + "/.config/delayos/shell-native").c_str(), F_OK) == 0 ? std::string("DelayOS Shell \u00B7 Wayland") : "KDE Plasma " + i["plasma"].str() + " \u00B7 Wayland");
            v_qt->set_text(i["qt"].str());
            v_up->set_text(i["uptime"].str());
        }));
        // "설치된 RAM" is what the memory modules add up to (32 GB), which the summary's MemTotal (30.4 GB)
        // is not: the same figure as the hardware page, whichever answer comes first
        ctx->call("hwinfo.memory", Json::arr(), guard([this](const Json &m) {
            if (m.has("error") || m["total"].str().empty()) return;
            ram_inst = m["total"].str();
            if (i.is_obj()) i.set("ram", ram_inst);
            v_ram->set_text(ram_inst);
        }));
    }

    void copy_all() {
        std::string t = tr("장치 이름: ") + i["hostname"].str() + tr("\n모델: ") + i["model"].str() + tr("\n프로세서: ") + i["cpu"].str() +
                        " (" + std::to_string(i["cores"].i()) + tr("스레드)\n메모리: ") + i["ram"].str() + tr("\n그래픽: ") + gpus(", ") +
                        tr("\n저장소: ") + i["disk"].str() + tr("\n운영 체제: ") + i["os"].str() + tr("\n커널: ") + i["kernel"].str() +
                        "\nPlasma: " + i["plasma"].str();
        Wl::get().set_clipboard(t);
        ctx->toast(tr("클립보드에 복사했습니다"));
    }
};
} // namespace
DS_SETTINGS_PAGE("about", AboutPage);
} // namespace ds::settings
