// 하는 일: 스토어의 뒤쪽 일: 앱 목록(Flathub + 저장소 AppStream)을 만들고, 검색하고, 설치됐는지 알려 줘요.
//          파이썬 store/storeback.py 를 그대로 옮겼어요 (같은 목록 파일·같은 검사·같은 결과 모양, 같은 index.json 캐시).
// 부르는 곳: src/store/ 의 화면, 시험 도구 delay-store-sbcli (storeback.home / .category / .search …).
#pragma once
#include <atomic>
#include <set>
#include <string>
#include <vector>
#include "syskit.h"

namespace ds::store::back {
// installer bumps this after a job ended (before it reports finished): a shared installed-set read before is dropped
extern std::atomic<long> jobs_done;

sk::Json status();
sk::Json build_index(bool force = false);
sk::Json home();
sk::Json category(const std::string &cid, int limit = 400);
sk::Json recommended();
sk::Json search(const std::string &q, int limit = 60);
sk::Json details(const std::string &app_id);
sk::Json installed_apps();
sk::Json installed_ids();
sk::Json updates();
sk::Json online();
sk::Json engine_plan(const std::string &app_id);
sk::Json launch_argv(const std::string &app_id, const std::string &source, const std::string &pkg);
sk::Json edition();
sk::Json catalog_doc();
bool refresh_appstream(int timeout = 300);
bool release_idle(int secs);      // drops the app index when unused for `secs` seconds; true when it did
// the Python function _lite for the home rows etc. needs no public API; installed state for the installer/UI:
struct Installed { std::set<std::string> flatpak, repo; };
Installed installed_set();
sk::Json brief(const std::string &pkg);   // {name, icon, summary} of a Store entry, null when unknown (builds the index)
} // namespace ds::store::back
