// 하는 일: 스토어 화면이 같이 쓰는 상태예요 (보고 있는 화면, 설치 작업, 설치된 앱, 번역 글).
// 부르는 곳: store/*.cpp (화면 부품과 화면들). main.qml 의 win / store 객체와 같은 일을 해요.
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include "installer.h"
#include "storeback.h"
#include "syskit.h"
#include "ui/controls.h"
#include "ui/edit.h"

namespace ds::store::ui {

namespace u = ds::ui;
using sk::Json;

std::string T(std::string_view ko);                        // translated text (sk::tr)
std::string T1(std::string_view ko, const std::string &a); // %1
std::string T2(std::string_view ko, const std::string &a, const std::string &b);
std::string fmt_size(double bytes);
std::string src_words(const std::string &s, const std::string &pkg);
std::string src_short(const std::string &s, const std::string &pkg);
std::string join_nonempty(const std::vector<std::string> &v, const char *sep);

struct JobState { double frac = 0; std::string text; };

enum class View { Home, Browse, Games, Windows, Installed, Mac, Linux, Search, App };

class Page;

// the one place all pages read from; changes call changed() so the visible pages repaint
class State {
public:
    static State &get();
    u::Window *win = nullptr;

    // ---- navigation ----
    View view = View::Home;
    std::vector<View> history;
    std::string category = "popular", query, app_id, game_id;
    Json home_data;                       // storeback.home()
    bool offline = false;
    Json ed = Json::obj({{"edition", "full"}, {"proton", true}, {"linux", true}});
    bool lite() const { return ed["edition"].s() == "lite"; }
    bool need_proton() const { return lite() && ed["proton"].b(true) == false; }
    bool wants_proton(const std::string &id) const;
    struct Choice { bool windows = true, android = true, linuxapps = true, mac = true; } chosen;
    void load_choice();
    bool can_back() const { return !history.empty() && view != View::Home; }
    void go(View v);
    void pick(View v);                    // the sidebar: a fresh start (clears the search)
    void open_app(const std::string &id);
    void back();
    void handle_args(const std::vector<std::string> &a);
    std::function<void()> nav_changed;    // shell: show the page for `view`
    std::function<void(const std::string &)> set_search_text;
    std::function<std::string()> search_text;

    // ---- install state ----
    std::map<std::string, JobState> jobs;
    std::set<std::string> removing;
    std::map<std::string, Json> key_src;
    std::map<std::string, bool> override_;
    std::set<std::string> inst_flatpak, inst_repo;
    std::map<std::string, std::string> eng_dest;
    int eng_busy = 0;
    bool lx_busy = false, lx_file_busy = false, close_when_idle = false;
    bool last_ok = true;                  // the result of the job that the last "finished" event is about
    bool is_installed(const Json &a) const;
    void set_job(const std::string &k, const JobState *v);
    void install(const Json &a);
    void engine_install(const Json &a);
    void remove(const Json &a);
    void remove_any(const Json &a);
    void launch(const Json &a);
    void refresh_installed();
    void install_proton();
    void restore_full();
    void update_all();
    ds::store::Installer *installer() { return inst_.get(); }
    bool busy_now();
    void quit_if_idle();
    void init_installer();
    int n_activity() const;               // jobs that count in the top-bar pill
    int n_installs() const;

    // ---- async helpers ----
    void check_net();
    void load_edition();
    void load_home();
    void toast(const std::string &text, const std::string &glyph = "g:check");

    // pages & widgets listen here; all are called on the UI thread
    int on_change(std::function<void()> f);   // any job / install state change
    void off_change(int id);
    int on_event(const std::string &what, std::function<void(const std::string &)> f);   // "finished", "home", "category", "query", "edition", "net"
    void off_event(int id);
    void emit(const std::string &what, const std::string &arg = {});
    void changed();

private:
    std::unique_ptr<ds::store::Installer> inst_;
    std::map<int, std::function<void()>> chg_;
    struct Ev { std::string what; std::function<void(const std::string &)> f; };
    std::map<int, Ev> ev_;
    int next_ = 1;
    bool dirty_ = false;
};

inline State &S() { return State::get(); }

// run a backend call on a worker, deliver on the UI thread (the answer is dropped when `alive` is gone)
void call(std::function<Json()> bg, std::function<void(const Json &)> fg);
// a widget that asks the backend holds one of these: its answer is dropped when the widget is gone (a page is destroyed while its call runs)
struct Alive {
    std::shared_ptr<bool> flag = std::make_shared<bool>(true);
    ~Alive() { *flag = false; }
};
void call(const Alive &owner, std::function<Json()> bg, std::function<void(const Json &)> fg);

// ---- drawing helpers shared by the widgets ----
void draw_app_icon(ds::Canvas &c, u::Widget *w, const std::string &icon, const ds::Rect &r, const std::string &fallback = "application-x-executable");
float draw_text(ds::Canvas &c, u::Text &t, float x, float top, float max_w, ds::Color col);   // returns the line height
ds::Color hex_color(const char *hex, float a = 1.f);

} // namespace ds::store::ui
