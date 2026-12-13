// 하는 일: 파일 탐색기의 파일 작업이에요 (fileops.py 를 옮김): 겹치지 않는 이름, 휴지통 넣기·목록·되돌리기·비우기,
//          영구 삭제, 옮기기(shutil.move), 폴더 크기 세기. 모두 막히는(blocking) 함수라 작업 스레드에서 불러요.
// 부르는 곳: core/ops.cpp, core/transfer.cpp, core/archive.cpp, 시험 도구 files-core-test.
#pragma once
#include "util.h"

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace dsf::core::fileops {

// $XDG_DATA_HOME/Trash (the home trash only, as the Python app)
const std::string &trash_dir();
const std::string &trash_files();
const std::string &trash_info();

std::string unique_name(const std::string &dir, const std::string &name);   // "a.txt" -> "a (2).txt"
std::string copy_name(const std::string &dir, const std::string &name);     // "a - 복사본.txt"

// Move to the trash; returns the name inside Trash/files ("" + err on failure; nothing left behind).
std::string trash(const std::string &path, Error &err);
struct TrashItem { std::string tname, path, orig, date; };
bool trash_item(const std::string &tname, TrashItem &out);
std::vector<TrashItem> trash_items();
std::string restore(const std::string &tname, Error &err);                    // returns the restored path
bool delete_forever(const std::string &path, Error &err);
void empty_trash();
void bump_trash_dirsizes();

// shutil.move: rename, or copy (symlinks kept, stat copied) + delete when it crosses filesystems.
bool move(const std::string &src, const std::string &dst, Error &err);
// shutil.copystat(follow_symlinks=False): mode, times, xattrs are not copied (Python copies "user.*" xattrs on
// Linux: we copy them too)
void copystat(const std::string &src, const std::string &dst);

struct DirSize { int64_t bytes = 0; int64_t files = 0; bool more = false; };
// lstat sizes of every file under path; stops after `limit` files (more = true). cancel: stop early.
DirSize dir_size(const std::string &path, int64_t limit = 200000, const std::atomic<bool> *cancel = nullptr);
// "%s (파일 %d개%s)" as Backend.computeSize shows it
std::string dir_size_text(const DirSize &d);

} // namespace dsf::core::fileops
