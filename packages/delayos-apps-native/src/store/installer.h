// 하는 일: 앱 설치와 제거를 줄 세워 하나씩 처리하고 진행률을 알려 줘요. Flatpak(libflatpak, 없으면 flatpak 명령)과 pacman(pkexec 도우미) 둘 다 다뤄요.
//          파이썬 syskit/installer.py 를 그대로 옮겼어요 (같은 명령, 같은 진행률 계산, 같은 멈춤 감시, 같은 실패 문구).
// 부르는 곳: src/store/ 화면. 콜백은 설치 스레드에서 불려요: 화면 쪽이 화면 스레드로 넘겨서 써요.
#pragma once
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>

namespace ds::store {

class Installer {
public:
    using ProgressCb = std::function<void(const std::string &key, double frac, const std::string &text)>;   // frac 0..1, -1 = unknown
    using FinishedCb = std::function<void(const std::string &key, bool ok, const std::string &msg)>;
    using ChangedCb = std::function<void()>;                                                              // queueChanged
    Installer(ProgressCb p, FinishedCb f, ChangedCb c);
    ~Installer();

    void install(const std::string &key, const std::string &source, const std::string &pkg);   // source "flathub" | "repo"
    void remove(const std::string &key, const std::string &source, const std::string &pkg);
    void update_all();            // key __update__
    void restore_full();          // key __edition__
    void install_proton();        // key __proton__
    bool busy(const std::string &key);
    bool active();
    double fraction(const std::string &key);

    // failure text a person can act on ("" for the rest); text = the tool's English error output
    static std::string explain(const std::string &text);
    // progress of a pacman / flatpak output line: 0..1, or -1 when the line says nothing (state = fraction before)
    static double line_fraction(const std::string &line, double before);

private:
    struct Job { std::string kind, key, source, pkg; };
    void enqueue(Job j);
    void worker();
    void emit(const std::string &key, double frac, const std::string &text);
    void done(const std::string &key, bool ok, const std::string &msg);
    void run_job(const Job &j);
    void run_process(const Job &j, const std::vector<std::string> &argv);
    void run_flatpak_install(const Job &j);

    ProgressCb on_progress_;
    FinishedCb on_finished_;
    ChangedCb on_changed_;
    std::mutex mu_;
    std::condition_variable cv_;
    std::deque<Job> queue_;
    bool has_cur_ = false;
    Job cur_;
    std::map<std::string, double> state_;
    bool quit_ = false;
    std::thread th_;
};

} // namespace ds::store
