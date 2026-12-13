// 하는 일: S3 모듈의 시작점 하나 (boot). 바의 S3 상태 칸이 처음 만들어질 때 한 번 불려요:
//          세션 가능 여부, 알림 서버 + 배너, OSD, 시스템 상태 구독, 트레이 호스트를 켜고,
//          팝업 첫 열림이 빠르도록 자주 쓰는 글자를 미리 래스터화해요.
// 부르는 곳: tray/status.cpp, tray/sni.cpp, power/controlcenter.cpp (어디서 먼저 불려도 한 번만 돌아요).
#include "core/i18n.h"
#include "core/loop.h"
#include "gfx/text.h"
#include "notify/banner.h"
#include "notify/server.h"
#include "session/kit.h"
#include "session/session.h"
#include "tray/state.h"

namespace ds::s3 {
namespace osd { void start(); }
namespace sni { void start(); }

void boot() {
    static bool done = false;
    if (done) return;
    done = true;
    session::refresh();
    notify::start();
    banner::start();
    osd::start();
    st::start();
    sni::start();
    // after the bar's first frame: the Control Center's own strings, so its first open is layout only
    Loop::get().after(1500, [] {
        const char *s[] = {"Wi-Fi", _("Bluetooth"), _("Dark mode"), _("Focus"), _("Power mode"), _("Game mode"), _("Display"),
                           _("Sound"), _("Snip"), _("Settings"), _("Lock"), _("Power"), tr_ctx("cc\004Desktop", "Desktop"), _("Notifications"),
                           _("Best performance"), _("Balanced"), _("Power saver"), _("Connected"), _("Not connected"), _("On"), _("Off")};
        for (const char *x : s) {
            text::prewarm(x, 13, Weight::SemiBold, 1.f);
            text::prewarm(x, 11, Weight::Normal, 1.f);
        }
        text::prewarm("0123456789%·", 12, Weight::Normal, 1.f);
    });
}
}
