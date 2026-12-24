// 하는 일: "연결 프로그램" 목록과 실행, 터미널 열기, 배경으로 설정, 기본 앱으로 열기예요 (main.py 의 openWith /
//          launchWith / openTerminal / setWallpaper / openFile, common/desktopdb.py 를 옮김).
//          고친 점: Exec 의 %f/%u 에 파일이 여럿이면 파일마다 한 번씩 실행, "--file=%f" 같은 인자 안의 코드도 바꾸고,
//          %i %c %k, Terminal=true, Path= 를 따라요. 터미널이 없으면 조용히 실패하지 않고 오류를 돌려줘요.
// 부르는 곳: 화면(S2)의 Backend. warm() 은 첫 선택 때나 시작 1.5초 뒤 작업 스레드에서 불러요.
#pragma once
#include <string>
#include <vector>

namespace dsf::core::apps {

struct App { std::string id, name, icon; };
struct Handler { App app; bool recommended; };
std::vector<Handler> handlers(const std::string &mime);
bool choose_app(const std::string &path, std::string &error);

void warm();                                                   // build the .desktop index (idempotent, thread-safe)
// apps for the file's (content-sniffed) MIME type, else its parents'; max 12. Blocking (reads the file): worker.
std::vector<App> open_with(const std::string &path);
// false + error when the app is unknown or could not start
bool launch_with(const std::string &desktop_id, const std::vector<std::string> &paths, std::string &error);
bool open_terminal(const std::string &path, std::string &error);   // delay-terminal, else konsole --workdir
bool set_wallpaper(const std::string &path, std::string &error);   // plasma-apply-wallpaperimage + the shell's OSD
// An in-process picker can receive the unhandled MIME type instead of spawning another picker.
bool open_file(const std::string &path, std::string &error, std::string *unhandled = nullptr);

// Exec line -> argv lists (one per instance), freedesktop Desktop Entry spec. exposed for tests.
std::vector<std::vector<std::string>> expand_exec(const std::string &exec, const std::vector<std::string> &paths,
                                                  const std::string &icon, const std::string &name, const std::string &file);

} // namespace dsf::core::apps
