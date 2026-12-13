// 하는 일: ZIP 만들기와 "여기에 압축 풀기"예요 (fileops.zip_paths / extract_here 를 libarchive 로 옮김).
//          zip 은 ".."·절대 경로 항목을 건너뛰고, tar·7z 등은 그런 항목·밖을 가리키는 링크·장치 파일이 하나라도
//          있으면 아예 풀지 않아요(9b8a6e3 의 파이썬과 같음). 한 파일짜리 .gz/.bz2/.xz/.zst 는 옆에 풀어요.
// 부르는 곳: core/ops.cpp (compress / extract), 화면(S2)의 메뉴는 extractable() 로 "여기에 압축 풀기"를 보여요.
#pragma once
#include "util.h"

#include <string>
#include <vector>

namespace dsf::core::archive {

// "여기에 압축 풀기" is offered for these names (zip tar tgz tbz2 txz tzst gz bz2 xz zst 7z, any case)
bool extractable(std::string_view name);
// ZIP of the items next to them; returns the new zip ("" + err; no half-written zip left behind)
std::string zip_paths(const std::vector<std::string> &paths, const std::string &dstdir, Error &err);
// returns what to select: the folder extracted into (a zip may give the parent folder) or the single file
std::string extract_here(const std::string &path, Error &err);
// unsafe entries met by the last extract_here on this thread (zip: skipped; tar: the one refused), for tests
int last_skipped();

} // namespace dsf::core::archive
