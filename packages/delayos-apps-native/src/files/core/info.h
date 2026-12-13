// 하는 일: 파일 한 개의 자세한 정보예요 (main.py info / crumbs 를 옮김): 세부 정보 창, 빠른 보기, 속성 창이 써요.
//          고친 점: "만든 날짜"는 statx 의 진짜 만든 시각(btime)이에요 (파이썬판은 ctime = 마지막 변경 시각).
// 부르는 곳: 화면(S2)의 Backend. info() 는 파일 내용을 읽어 종류를 알아내니 작업 스레드에서 불러요.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace dsf::core::info {

struct Crumb { std::string name, path; };
// "내 파일 › 문서" (paths under home start at 내 파일; elsewhere the first is 이 컴퓨터)
std::vector<Crumb> crumbs(const std::string &path);

struct Info {
    bool ok = false;
    std::string name, path, kind, icon, modified, created, opened, where, size, modified_long, contains, preview, mime;
    bool is_dir = false, is_image = false, is_text = false;
    int64_t bytes = 0;
};
Info info(const std::string &path, bool show_hidden);
bool is_image_name(const std::string &path);          // by extension, as the listing's isImage role

} // namespace dsf::core::info
