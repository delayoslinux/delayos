// 하는 일: 설정 앱 뒷단(sb/)이 쓰는 이름들이에요. 대부분 공용 sk(src/common/syskit.h)를 그대로 가져오고,
//          파이썬 sb 와 똑같이 쓰는 sh/out/kread/kwrite 모양과 시험 도구(sbcli)용 함수 표(SB_FN)만 여기 있어요.
// 부르는 곳: src/settings/sb/*.cpp, sbcli.cpp.
#pragma once
#include "../../common/syskit.h"

namespace ds::settings::sb {

using sk::Json;
using sk::err;
using sk::ok;
using sk::have;
using sk::parallel;
using sk::detach;
using sk::Ini;
using sk::read_ini;
using sk::locale_code;
using sk::korean;
using sk::tr;
using sk::T;
using sk::Entry;
using sk::parse_desktop;
using sk::name_of;
using sk::loc;
using sk::eget;
using sk::exec_base;
using sk::desktop_dirs;
using sk::home;
using sk::config_home;
using sk::data_home;
using sk::runtime_dir;
using sk::env;
using sk::read_file;
using sk::write_file;
using sk::exists;
using sk::is_dir;
using sk::is_file;
using sk::mkdirs;
using sk::list_dir;
using sk::glob_ext;
using sk::basename;
using sk::dirname;
using sk::expand_user;
using sk::strip;
using sk::lower;
using sk::starts;
using sk::ends;
using sk::split;
using sk::split_ws;
using sk::lines;
using sk::join;
using sk::replace_all;
using sk::contains;
using sk::fmt;
using sk::shq;

// ---- the Python syskit shapes the sb modules were written against
using Run = sk::Res;
using Env = std::vector<std::pair<std::string, std::string>>;
Run sh(const std::vector<std::string> &argv, int timeout_s = 20, const Env &env = {}, const std::string *input = nullptr,
       bool merge_err = false);
inline Run sh_c(const std::string &script, int timeout_s = 20) { return sk::sh_c(script, timeout_s); }
// Python out(): stdout stripped whatever the exit code
inline std::string out(const std::vector<std::string> &argv, int timeout_s = 20) { return sk::pyout(argv, timeout_s); }
// groups: nested groups [A][B]
std::string kread(std::string_view file, const std::vector<std::string> &groups, std::string_view key, std::string_view def = "");
inline std::string kread(std::string_view file, std::string_view group, std::string_view key, std::string_view def = "") {
    return sk::kread(std::string(file), std::string(group), std::string(key), std::string(def));
}
bool kwrite(std::string_view file, const std::vector<std::string> &groups, std::string_view key, std::string_view value,
            std::string_view type = "");
inline bool kwrite(std::string_view file, std::string_view group, std::string_view key, std::string_view value,
                   std::string_view type = "") {
    return sk::kwrite_typed(std::string(file), std::string(group), std::string(key), std::string(value), std::string(type));
}

// ---- function table for the CLI test (sbcli): "appearance.state" -> fn(args array), registered with SB_FN
using Fn = Json (*)(const Json &args);
void register_fn(const char *name, Fn fn);
Fn find_fn(std::string_view name);
std::vector<std::string> fn_names();
struct Reg { Reg(const char *n, Fn f) { register_fn(n, f); } };
#define SB_CAT2(a, b) a##b
#define SB_CAT(a, b) SB_CAT2(a, b)
#define SB_FN(name, lambda) static ::ds::settings::sb::Reg SB_CAT(sb_reg_, __LINE__)(name, lambda)

} // namespace ds::settings::sb
