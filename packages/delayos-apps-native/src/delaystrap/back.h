// 하는 일: 로블록스 런처(DelayStrap) C++ 판의 뒷단이에요. Python dsback.py(+ watch.py 의 기록 함수, onboard.py 의
//          need/cancel)를 그대로 옮겼어요: 같은 파일, 같은 형식, 같은 검사, 같은 문구.
// 부르는 곳: src/delaystrap/ 의 화면 코드. 오래 걸리는 것(health, storage, mangohud_install, fix_nvidia, handler_status,
//            cleanup)은 화면 쪽이 sk::work::run 으로 일꾼 스레드에서 불러요. 나머지는 파일 몇 개라 바로 불러요.
#pragma once
#include "syskit.h"
#include <string>
#include <vector>

namespace dsb {
using sk::Json;

// ---- paths
extern const char *APP;                    // org.vinegarhq.Sober
std::string var_dir();                     // ~/.var/app/org.vinegarhq.Sober
std::string cfg_path();                    // .../config/sober/config.json
std::string logs_dir_path();               // .../data/sober/sober_logs
std::string conf_dir();                    // $XDG_CONFIG_HOME/delaystrap
std::string deploy_dir();                  // the active Sober deployment ("" = not installed)
std::string tier();                        // potato | low | mid | high

// ---- Python's json.dumps: indent < 0 = one line with ", " / ": "; sort = sort_keys; UTF-8 kept
std::string pyjson(const Json &j, int indent = -1, bool sort = false);

// ---- dsback.status() and the Sober config
Json status();
Json set_key(const std::string &key, const Json &value);
Json set_fflag(const std::string &name, const Json &value);
Json set_fflags(const Json &changes);      // {name: value | null}
Json del_fflag(const std::string &name, bool force = false);
Json export_fflags(const std::string &path);
Json import_fflags(const std::string &path);
Json apply_preset(const std::string &name, bool only_unset = false);
Json first_run();
Json reset_config();
Json restore_backup();

// ---- launch.conf
Json read_opts();
Json set_opt(const std::string &key, const std::string &value);

// ---- ui.json
Json ui_get();
Json ui_set(const std::string &key, const Json &value);

// ---- shortcuts, games, integrations
Json shortcuts();
Json set_desktop(const std::string &sid, bool on, const std::string &name = "", const std::string &icon = "");
Json set_start_menu(bool on);
std::string game_uri(const std::string &place, const std::string &kind, const std::string &code, const std::string &instance);
Json games();
Json add_game(const std::string &name, const std::string &place, const std::string &kind, const std::string &code,
              const std::string &instance);
Json del_game(const std::string &uri);
Json game_desktop(const std::string &uri, const std::string &name);
std::vector<std::string> integrations();
Json set_integrations(const std::vector<std::string> &lines);

// ---- 관리자 / cleanup / profiles / misc
Json storage();                            // slow (walks Sober's folders)
Json cleanup(const std::string &what, int days);
Json export_profile(const std::string &path);
Json import_profile(const std::string &path);
Json news();
Json gpu();
Json handler_status();                     // slow (two xdg-mime)
Json set_handler();
std::string logs_dir();
Json mods_cleanup();

// ---- GlobalBasicSettings_13.xml
Json gbs_status();
Json gbs_set(const std::string &name, const std::string &value);
Json gbs_restore();
bool sober_running();                      // pgrep -x sober

// ---- MangoHud / NVIDIA / health
Json mangohud_info(const std::string *deploy = nullptr);
Json mangohud_install();                   // slow
Json health();                             // slow (network)
Json fix_nvidia();                         // slow

// ---- recent games (watch.py history.json)
Json history();
Json history_clear();
Json history_remove(const std::string &place);

// ---- onboard.py
bool onboard_need();
bool onboard_cancel();
} // namespace dsb
