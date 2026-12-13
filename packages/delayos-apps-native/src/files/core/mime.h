// 하는 일: 파일 종류(MIME) 알아내기예요. freedesktop shared-mime-info (/usr/share/mime 의 globs2, magic,
//          subclasses, aliases, icons, generic-icons, <type>.xml 의 설명)를 직접 읽고, Qt QMimeDatabase 와 같은
//          순서로 골라요 (이름 → 겹치면 내용 → 글자 파일 검사). 파이썬판은 QMimeDatabase 를 썼어요.
// 부르는 곳: core/info.cpp (종류·미리보기), core/apps.cpp (연결 프로그램), 화면(S2)의 폴더 목록 (for_name: 이름만).
#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace dsf::core::mime {

// by name only (QMimeDatabase::MatchExtension): the listing's kind and icon. "" name -> application/octet-stream
std::string for_name(std::string_view filename);
// name and content (MatchDefault): reads up to 16 KiB of the file. Directories: inode/directory.
std::string for_file(const std::string &path);
std::string canonical(std::string_view type);               // alias -> real type
std::vector<std::string> parents(std::string_view type);    // QMimeType::parentMimeTypes (with the implicit ones)
bool inherits(std::string_view type, std::string_view base);
std::string comment(std::string_view type);                 // the description in the UI language ("" when none)
std::string icon_name(std::string_view type);               // QMimeType::iconName
std::string generic_icon_name(std::string_view type);       // QMimeType::genericIconName
// main.py kind_of / icon_of
std::string kind_of(const std::string &path, bool is_dir, std::string_view type = {});
std::string icon_of(const std::string &path, bool is_dir, std::string_view type = {});

} // namespace dsf::core::mime
