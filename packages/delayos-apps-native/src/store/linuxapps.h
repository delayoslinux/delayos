// 하는 일: 스토어 "리눅스 앱" 화면의 뒷단이에요. 지금 상태·추천 목록·디스크 사용량은 파이썬 linuxapps.py 와 같은 결과를 C++ 로 바로 읽어요.
//          검색·설치·제거·.deb/.rpm 설치는 같은 일을 하는 /usr/bin/delay-linuxapp (시작 메뉴에 내보낸 앱도 이걸 써요)을 불러서 해요:
//          컨테이너 만들기·패키지 관리자·내보내기가 한 곳에만 있도록 해요 (설치할 때만 잠깐 파이썬이 떠요).
// 부르는 곳: src/store/ 화면, 시험 도구 delay-store-sbcli (linuxapps.status / .catalog / .usage / .search).
#pragma once
#include <string>
#include <vector>
#include "syskit.h"

namespace ds::store::linuxapps {
sk::Json status();                              // {tools, distros:[{id,label,box,exists,apps:[{pkg,name,files,when}]}]}
sk::Json catalog(const std::string &distro);    // curated apps
sk::Json usage();                               // {total, distros:[{id,label,image,container,total}]}
sk::Json search(const std::string &distro, const std::string &q);   // delay-linuxapp search (network, at most 24 rows)
// argv of a job: install DISTRO PKG | install-file FILE [debian] | remove DISTRO PKG; the output has "@@ <pct> <text>" lines
std::vector<std::string> job_argv(const std::string &kind, const std::string &a, const std::string &b = "");
bool parse_progress(const std::string &line, int &pct, std::string &text);
} // namespace ds::store::linuxapps
