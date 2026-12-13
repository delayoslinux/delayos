// 하는 일: libdelayui 앱의 시작과 실행. Wayland 연결(layer-shell 없이), 테마/글꼴/언어 읽기,
//          SIGTERM 으로 깨끗이 끝내기, 설정(kdeglobals) 바뀌면 테마 다시 읽기, 마지막 창이 닫히면 끝.
// 부르는 곳: libdelayui 를 쓰는 앱의 main().
//   int main(int argc, char **argv) {
//       if (!ds::ui::app::init(argc, argv, "delay-files")) return 1;
//       auto *w = new ds::ui::Window(_("파일"), "org.delayos.files", 1000, 640);
//       w->set_root(...); w->show();
//       return ds::ui::app::run();
//   }
#pragma once
#include <functional>

namespace ds::ui::app {
// text_domain: the app's own gettext domain (bound to /usr/share/locale); the toolkit's strings use
// "delay-shell-native". false when there is no Wayland display.
bool init(int argc, char **argv, const char *text_domain = nullptr);
int run();
void quit(int code = 0);
extern bool quit_on_last_window;          // default true
extern std::function<void()> on_settings_changed;   // theme/language re-read (SIGUSR1, kdeglobals change)
void window_closed();                     // internal (Window::close)
}
