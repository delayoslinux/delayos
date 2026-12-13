// 하는 일: 자식 프로세스. 출력을 줄 단위로 받고(진행률 "(\d+)%" 같은 것), 끝나면 종료 코드를 받아요.
//          루프를 막지 않아요(pidfd + 파이프를 epoll 로 봐요). 떼어 놓고 실행(detach), xdg-open 도 있어요.
// 부르는 곳: libdelayui 앱 (Store 의 flatpak/pkexec, DelayStrap …).
#pragma once
#include <functional>
#include <string>
#include <sys/types.h>
#include <vector>

namespace ds::proc {
struct Options {
    std::function<void(const std::string &line)> on_line;   // stdout (and stderr when merge_stderr), per line, no '\n'
    std::function<void(const std::string &line)> on_err;    // stderr per line when not merged
    std::function<void(int code)> on_exit;                  // exit code; 128 + signal when killed; -1 = could not start
    bool merge_stderr = true;
    std::string cwd;
    std::vector<std::string> env;                           // extra "NAME=value"
    std::string stdin_data;                                 // written to its stdin, then closed
};
// start argv[0] (searched in PATH); the pid, or -1 (on_exit(-1) is still called, later on the loop)
pid_t spawn(const std::vector<std::string> &argv, Options o);
bool kill(pid_t pid, int sig = 15);                         // a child started with spawn (its process group)
// not a child: own session, no output, nothing waits (launch::run)
bool detach(const std::vector<std::string> &argv);
bool open_uri(const std::string &uri);                      // xdg-open, detached
}
