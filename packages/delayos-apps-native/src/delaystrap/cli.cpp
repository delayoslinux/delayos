// 하는 일: DelayStrap 뒷단 시험 도구예요. `delay-strap-cli 함수 [JSON 인자...]` 로 부르면 결과를 JSON 한 줄로 찍어요.
//          파이썬 dsback 결과와 나란히 비교하려고 써요 (설치하지 않아요).
// 부르는 곳: 사람이 시험할 때만.
#include "back.h"
#include <cstdio>

using sk::Json;
int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s func [json args]\n", argv[0]); return 2; }
    std::string f = argv[1];
    std::vector<Json> a;
    for (int i = 2; i < argc; i++) {
        bool ok = false;
        Json j = Json::parse(argv[i], &ok);
        a.push_back(ok ? j : Json(argv[i]));
    }
    auto S = [&](size_t i) { return i < a.size() ? (a[i].is_str() ? a[i].s() : dsb::pyjson(a[i])) : std::string(); };
    auto A = [&](size_t i) { return i < a.size() ? a[i] : Json(); };
    Json r;
    if (f == "status") r = dsb::status();
    else if (f == "set_key") r = dsb::set_key(S(0), A(1));
    else if (f == "set_fflag") r = dsb::set_fflag(S(0), A(1));
    else if (f == "set_fflags") r = dsb::set_fflags(A(0));
    else if (f == "del_fflag") r = dsb::del_fflag(S(0), A(1).truthy());
    else if (f == "export_fflags") r = dsb::export_fflags(S(0));
    else if (f == "import_fflags") r = dsb::import_fflags(S(0));
    else if (f == "apply_preset") r = dsb::apply_preset(S(0), A(1).truthy());
    else if (f == "first_run") r = dsb::first_run();
    else if (f == "reset_config") r = dsb::reset_config();
    else if (f == "restore_backup") r = dsb::restore_backup();
    else if (f == "read_opts") r = dsb::read_opts();
    else if (f == "set_opt") r = dsb::set_opt(S(0), S(1));
    else if (f == "ui_get") r = dsb::ui_get();
    else if (f == "ui_set") r = dsb::ui_set(S(0), A(1));
    else if (f == "shortcuts") r = dsb::shortcuts();
    else if (f == "set_desktop") r = dsb::set_desktop(S(0), A(1).truthy(), S(2), S(3));
    else if (f == "set_start_menu") r = dsb::set_start_menu(A(0).truthy());
    else if (f == "game_uri") r = dsb::game_uri(S(0), S(1), S(2), S(3));
    else if (f == "games") r = dsb::games();
    else if (f == "add_game") r = dsb::add_game(S(0), S(1), a.size() > 2 ? S(2) : "game", S(3), S(4));
    else if (f == "del_game") r = dsb::del_game(S(0));
    else if (f == "game_desktop") r = dsb::game_desktop(S(0), S(1));
    else if (f == "integrations") r = Json::strs(dsb::integrations());
    else if (f == "set_integrations") { std::vector<std::string> v; Json a0 = A(0); for (auto &x : a0.items()) v.push_back(x.str()); r = dsb::set_integrations(v); }
    else if (f == "storage") r = dsb::storage();
    else if (f == "cleanup") r = dsb::cleanup(S(0), (int)A(1).i());
    else if (f == "export_profile") r = dsb::export_profile(S(0));
    else if (f == "import_profile") r = dsb::import_profile(S(0));
    else if (f == "news") r = dsb::news();
    else if (f == "gpu") r = dsb::gpu();
    else if (f == "handler_status") r = dsb::handler_status();
    else if (f == "set_handler") r = dsb::set_handler();
    else if (f == "logs_dir") r = dsb::logs_dir();
    else if (f == "mods_cleanup") r = dsb::mods_cleanup();
    else if (f == "gbs_status") r = dsb::gbs_status();
    else if (f == "gbs_set") r = dsb::gbs_set(S(0), S(1));
    else if (f == "gbs_restore") r = dsb::gbs_restore();
    else if (f == "mangohud_info") r = dsb::mangohud_info();
    else if (f == "health") r = dsb::health();
    else if (f == "history") r = dsb::history();
    else if (f == "history_clear") r = dsb::history_clear();
    else if (f == "history_remove") r = dsb::history_remove(S(0));
    else if (f == "need") r = Json::obj({{"need", dsb::onboard_need()}});
    else if (f == "pyjson") r = Json(dsb::pyjson(A(0), (int)A(1).i(-1), A(2).truthy()));
    else { fprintf(stderr, "unknown %s\n", f.c_str()); return 2; }
    printf("%s\n", dsb::pyjson(r, -1, true).c_str());
    return 0;
}
