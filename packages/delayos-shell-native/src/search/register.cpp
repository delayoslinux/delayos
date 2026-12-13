// 하는 일: S2 모듈의 시작 준비. 셸이 켜진 뒤 첫 루프 차례에 클립보드 기록을 켜고(복사가 있을 때만 깨어나요),
//          시작 메뉴/검색 창에 처음 보일 글자를 미리 래스터화해 첫 열림을 빠르게 해요.
// 부르는 곳: 정적 등록 (main 이전에 만들어지고, 일은 루프가 돈 뒤 한 번).
#include "core/i18n.h"
#include "core/loop.h"
#include "gfx/text.h"
#include "search/clip.h"
#include "search/kit.h"
#include "ui/theme.h"

namespace ds {
namespace {
struct Init {
    Init() {
        Loop::get().defer([] {
            clip::init();
            const float s = 1.f;
            text::prewarm(_("Search apps, settings and the web"), theme::T::fsRow, Weight::Normal, s);
            text::prewarm(_("Search for apps, files and the web"), theme::T::fsBody, Weight::Normal, s);
            text::prewarm(_("Pinned"), theme::T::fsBody, Weight::SemiBold, s);
            text::prewarm(_("All apps"), theme::T::fsSmall, Weight::Medium, s);
            text::prewarm(kit::tr_ctx("start\004Recommended", "Recommended"), theme::T::fsBody, Weight::SemiBold, s);
        });
    }
} g_init;
}
}
