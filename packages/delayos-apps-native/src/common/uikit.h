// 하는 일: libdelayui 앱이 같이 쓰는 실행 도구예요. 오래 걸리는 일은 일꾼 스레드에서 돌리고 결과는 화면 스레드로
//          돌려주고(work::run), 명령을 돌리며 줄마다 받아 보고(work::spawn), 앱을 한 개만 켜요(instance).
// 부르는 곳: src/settings (설정), 다른 C++ 앱. (sbcli 같은 창 없는 도구는 syskit 만 써요.)
#pragma once
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace sk::work {
// bg runs on a worker thread (at most 8, started on demand; long calls such as a Wi-Fi connect do not hold
// the short ones back), then fg runs on the ds::Loop thread. Never touch widgets in bg.
void run(std::function<void()> bg, std::function<void()> fg);

// A command with its output read line by line (stdout + stderr together, split at \r and \n, empty lines
// dropped), as the Python sys.spawn: env LC_ALL=C. done(rc): rc = exit code; 127 = could not start.
// Returns an id (cancel() kills the process group) or -1.
int spawn(const std::vector<std::string> &argv, std::function<void(std::string_view line)> line,
          std::function<void(int rc)> done, const std::vector<std::string> &env = {"LC_ALL=C"});
void cancel(int id);
bool running(int id);
} // namespace sk::work

namespace sk::instance {
// The single-instance socket of apps/common/instance.py ($XDG_RUNTIME_DIR/delayos-<app_id>-<uid>.sock,
// arguments joined by \x1f and ended by \n, one byte \x06 back; delay-launch.c speaks the same).
// forward(): true when a running instance took the arguments (with the activation token) -> exit.
bool forward(const std::string &app_id, const std::vector<std::string> &args);
// listen(): bind the socket and hand later starts to cb (on the loop thread). false = could not bind.
bool listen(const std::string &app_id, std::function<void(std::vector<std::string> args, std::string token)> cb);
void release();   // stop listening (quitting)
} // namespace sk::instance
