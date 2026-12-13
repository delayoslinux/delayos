// 하는 일: 게임 카탈로그 상태(GameStore)와 게임 카드 (게임 화면, Windows 앱 화면, 검색 결과가 같이 써요).
// 부르는 곳: store/pages.cpp, store/pages2.cpp, store/pages3.cpp
#pragma once
#include "pages.h"

namespace ds::store::ui {

// GameStore.qml: the games catalog (storegames.view) and what a game's button does
struct GameStore {
    Json cat;                             // storegames.view()
    bool loading = false, again = false;
    std::string busy_id;                  // game whose button was just pressed (a short lock against double clicks)
    std::map<std::string, Json> after;    // installer key -> {argv, name}: start once the dependency is installed
    int unlock = -1;
    void reload();
    void ensure();
    Json game(const std::string &id) const;
    std::string job_key(const Json &g) const;
    void open(const Json &g);
    void act(const Json &g);
};
GameStore &gstore();
void gstore_hook();

void draw_game_art(ds::Canvas &c, const Json &g, const ds::Rect &r, float radius, float logo_scale);
void draw_game_action(ds::Canvas &c, const ds::Rect &r, const Json &g, bool hover);

class GameCard : public u::Widget {
public:
    explicit GameCard(Json g);
    Json game;
    std::function<void(const Json &)> open;
    u::Size measure(float w) override { return {w > 0 ? w : 225, 256}; }
    bool focusable() const override { return true; }
    void on_hover(bool) override { act_hov_ = false; update(); }
    void on_move(float x, float y) override;
    bool on_press(float, float, int b) override { update(); return b == 0x110; }
    void on_release(float, float, int) override { update(); }
    void on_click(float x, float y, int b) override;
    bool on_key(const ds::KeyEvent &e) override;
    void paint(ds::Canvas &c, const ds::Rect &) override;
private:
    u::Text name_, pub_;
    bool act_hov_ = false;
    ds::Rect act_rect() const;
};

// the "게임" row of the search results
class GameResults : public u::Box {
public:
    GameResults();
    ~GameResults() override;
    std::function<void(int)> count_changed;
    void set_query(const std::string &q);
private:
    Alive alive_;
    u::Label *head_ = nullptr;
    Flow *grid_ = nullptr;
    std::string query_;
    Json res_ = Json::arr();
    int e1_ = 0;
    void load();
};

void open_linux_file(const std::string &path);   // the .deb / .rpm dialog (LinuxFileDialog.qml)
void pages3_init();                              // hooks the "linuxfile" event

} // namespace ds::store::ui
