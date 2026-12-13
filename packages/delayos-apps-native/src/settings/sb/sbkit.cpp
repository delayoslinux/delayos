// 하는 일: sbkit.h 의 파이썬 모양 도우미(sh/kread/kwrite)와 시험 도구용 함수 표예요.
// 부르는 곳: src/settings/sb/*.cpp, sbcli.cpp.
#include "sbkit.h"

#include <algorithm>

namespace ds::settings::sb {

Run sh(const std::vector<std::string> &argv, int timeout_s, const Env &env, const std::string *input, bool merge_err) {
    std::vector<std::string> e;
    for (auto &kv : env) e.push_back(kv.first + "=" + kv.second);
    return sk::sh(argv, timeout_s, e, input, merge_err);
}
static std::string joined(const std::vector<std::string> &groups) { return sk::join(groups, "\x1d"); }
std::string kread(std::string_view file, const std::vector<std::string> &groups, std::string_view key, std::string_view def) {
    return sk::kread(std::string(file), joined(groups), std::string(key), std::string(def));
}
bool kwrite(std::string_view file, const std::vector<std::string> &groups, std::string_view key, std::string_view value,
            std::string_view type) {
    return sk::kwrite_typed(std::string(file), joined(groups), std::string(key), std::string(value), std::string(type));
}

namespace {
std::vector<std::pair<const char *, Fn>> &table() { static std::vector<std::pair<const char *, Fn>> t; return t; }
}
void register_fn(const char *name, Fn fn) { table().emplace_back(name, fn); }
Fn find_fn(std::string_view name) {
    for (auto &[n, f] : table()) if (name == n) return f;
    return nullptr;
}
std::vector<std::string> fn_names() {
    std::vector<std::string> o;
    for (auto &[n, f] : table()) o.emplace_back(n);
    std::sort(o.begin(), o.end());
    return o;
}

} // namespace ds::settings::sb
