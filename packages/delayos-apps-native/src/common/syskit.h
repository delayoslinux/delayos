// 하는 일: DelayOS C++ 앱이 같이 쓰는 작은 도구(sk)예요. 파이썬 syskit/kcfg/i18n/desktopdb 를 그대로 옮겼어요:
//          명령 실행(out/run/sh), KDE 설정 읽기(kread, kcfg 순서)·쓰기(kwrite = kwriteconfig6), JSON 값, 번역(tr),
//          .desktop 파일 읽기, 파일 도우미. 예외·RTTI 없이 써요. v1 은 S6 이 썼고, 이후 S3 이 맡아요.
// 부르는 곳: src/settings/sb/*.cpp (설정 앱 뒷단), 다른 앱의 뒷단.
#pragma once
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <map>
#include <set>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sk {

// ---------------------------------------------------------------- JSON value (the shape of the Python results)
class Json {
public:
    enum Type : uint8_t { Null, Bool, Int, Num, Str, Arr, Obj };
    Json() = default;
    Json(std::nullptr_t) {}
    Json(bool v) : t_(Bool), b_(v) {}
    Json(int v) : t_(Int), i_(v) {}
    Json(long v) : t_(Int), i_(v) {}
    Json(long long v) : t_(Int), i_(v) {}
    Json(unsigned v) : t_(Int), i_(v) {}
    Json(unsigned long v) : t_(Int), i_((int64_t)v) {}
    Json(unsigned long long v) : t_(Int), i_((int64_t)v) {}
    Json(double v) : t_(Num), d_(v) {}
    Json(const char *v) : t_(Str), s_(v ? v : "") {}
    Json(std::string v) : t_(Str), s_(std::move(v)) {}
    Json(std::string_view v) : t_(Str), s_(v) {}
    static Json arr() { Json j; j.t_ = Arr; return j; }
    static Json obj() { Json j; j.t_ = Obj; return j; }
    static Json arr(std::initializer_list<Json> l) { Json j = arr(); for (auto &x : l) j.a_.push_back(x); return j; }
    // {{"ok", true}, {"error", "x"}}
    static Json obj(std::initializer_list<std::pair<const char *, Json>> l) {
        Json j = obj(); for (auto &[k, v] : l) j.o_.emplace_back(k, v); return j;
    }
    static Json strs(const std::vector<std::string> &v) { Json j = arr(); for (auto &s : v) j.a_.emplace_back(s); return j; }

    Type type() const { return t_; }
    bool is_null() const { return t_ == Null; }
    bool is_str() const { return t_ == Str; }
    bool is_arr() const { return t_ == Arr; }
    bool is_obj() const { return t_ == Obj; }
    bool is_num() const { return t_ == Int || t_ == Num; }
    // values with JS-like leniency: wrong type -> default
    bool b(bool def = false) const { return t_ == Bool ? b_ : t_ == Int ? i_ != 0 : def; }
    int64_t i(int64_t def = 0) const { return t_ == Int ? i_ : t_ == Num ? (int64_t)d_ : t_ == Bool ? b_ : def; }
    double d(double def = 0) const { return t_ == Num ? d_ : t_ == Int ? (double)i_ : def; }
    const std::string &s() const { static const std::string e; return t_ == Str ? s_ : e; }
    std::string str(std::string def = "") const { return t_ == Str ? s_ : def; }
    // truthiness as Python: None/False/0/""/[]/{} are false
    bool truthy() const;

    // arrays
    size_t size() const { return t_ == Arr ? a_.size() : t_ == Obj ? o_.size() : 0; }
    const Json &operator[](size_t k) const { return k < a_.size() && t_ == Arr ? a_[k] : none(); }
    Json &push(Json v) { if (t_ != Arr) { *this = arr(); } a_.push_back(std::move(v)); return a_.back(); }
    std::vector<Json> &items() { return a_; }
    const std::vector<Json> &items() const { return a_; }
    // objects (insertion order kept, as Python dicts)
    const Json &operator[](std::string_view key) const;
    const Json &operator[](const char *key) const { return (*this)[std::string_view(key)]; }
    bool has(std::string_view key) const;
    Json &set(std::string_view key, Json v);     // replaces or appends; returns *this
    Json *find(std::string_view key);
    void erase(std::string_view key);
    std::vector<std::pair<std::string, Json>> &fields() { return o_; }
    const std::vector<std::pair<std::string, Json>> &fields() const { return o_; }

    std::string dump() const;                    // compact, UTF-8 kept as is
    static Json parse(std::string_view text, bool *ok = nullptr);
    // a big top-level object read member by member: the members of `big` go to `each` one at a time (no whole tree in memory), the rest is returned
    static Json parse_members(std::string_view text, std::string_view big, const std::function<void(const std::string &, Json &&, size_t, size_t)> &each, bool *ok = nullptr);
    bool operator==(const Json &o) const;
    static const Json &none();

private:
    Type t_ = Null;
    bool b_ = false;
    int64_t i_ = 0;
    double d_ = 0;
    std::string s_;
    std::vector<Json> a_;
    std::vector<std::pair<std::string, Json>> o_;
};
inline Json err(std::string msg) { return Json::obj({{"error", Json(std::move(msg))}}); }
inline Json ok(bool v = true) { return Json::obj({{"ok", v}}); }

// ---------------------------------------------------------------- processes (syskit.sh / out / have / parallel)
// env entries are "KEY=value", added to (or replacing in) the inherited environment. stderr goes to /dev/null.
struct Res { int rc = 127; std::string out; };
// Python sh(): rc = exit code (-signal when killed); 127 + "" when it could not start or ran past the timeout.
// input: written to stdin (else /dev/null). merge_err: stderr into the output too.
Res sh(const std::vector<std::string> &argv, int timeout_s = 20, const std::vector<std::string> &env = {},
       const std::string *input = nullptr, bool merge_err = false);
inline Res sh_c(const std::string &script, int timeout_s = 20) { return sh({"sh", "-c", script}, timeout_s); }
std::optional<std::string> out(const std::vector<std::string> &argv, int timeout_s = 20);   // stdout (stripped, as Python out) when rc == 0
int run(const std::vector<std::string> &argv, int timeout_s = 20);                          // rc; 127 = could not start
std::string pyout(const std::vector<std::string> &argv, int timeout_s = 20);   // Python out(): stdout stripped, any rc
bool have(std::string_view binary);                                          // on $PATH and executable
std::set<std::string> pacman_names();                                          // installed package names (pacman local db dirs; pacman -Qq when unreadable)
// run each callable on its own thread, wait for all (syskit.parallel)
void parallel(std::initializer_list<std::function<void()>> calls);
void parallel(const std::vector<std::function<void()>> &calls);
// start detached (no wait, no output); false when it could not start
bool detach(const std::vector<std::string> &argv);

// ---------------------------------------------------------------- KConfig (syskit.kread / kwrite, kcfg.py)
// file: name under $XDG_CONFIG_HOME ("kdeglobals") or absolute path. group: nested groups joined by \x1d
// ("Applications\x1dorg.foo.App" = [Applications][org.foo.App]).
// Cascade ~/.config/<f>, ~/.config/kdedefaults/<f>, $XDG_CONFIG_DIRS/<f> (absolute path: that file only);
// value unescaped (\s \t \n \r \\) and stripped; def is returned stripped when no file has the key.
std::string kread(const std::string &file, const std::string &group, const std::string &key, const std::string &def = {});
// kwriteconfig6 --file f [--notify] --group g... --key k value; true on rc 0
bool kwrite(const std::string &file, const std::string &group, const std::string &key, const std::string &val,
            bool notify = false);
// the same with --type (bool, int, path …)
bool kwrite_typed(const std::string &file, const std::string &group, const std::string &key, const std::string &val,
                  const std::string &type, bool notify = false);
// whole-file INI view (ordered), for files a module parses itself
struct Ini {
    struct Group { std::string name; std::vector<std::pair<std::string, std::string>> kv; };
    std::vector<Group> groups;                  // name as written between the brackets ("Desktop Entry", "A][B")
    const Group *group(std::string_view name) const;
    std::string get(std::string_view group, std::string_view key, std::string_view def = "") const;
    bool has(std::string_view group, std::string_view key) const;
};
Ini read_ini(const std::string &path, bool *exists = nullptr);

// ---------------------------------------------------------------- i18n (common/i18n.py)
std::string locale_code();            // DELAYOS_LANG, LANGUAGE, LC_ALL, LC_MESSAGES, LANG; default en_US
bool korean();                        // the UI language is the source language
std::string tr(std::string_view ko);  // first table of the chain that has it, else the Korean text
std::string T(std::string_view ko, std::string_view en);

// ---------------------------------------------------------------- .desktop files (common/desktopdb.py)
using Entry = std::map<std::string, std::string, std::less<>>;   // [Desktop Entry] keys (session language + plain)
bool parse_desktop(const std::string &path, Entry &out);
std::string name_of(const Entry &e);                          // Name[ll_CC], Name[ll], Name (en: Name)
std::string loc(const Entry &e, std::string_view key, std::string_view def = "");   // pkgs._loc
std::string eget(const Entry &e, std::string_view key, std::string_view def = "");
std::string exec_base(const Entry &e);
extern const std::vector<std::string> &desktop_dirs();       // desktopdb.DIRS

// ---------------------------------------------------------------- files and strings
std::string home();
std::string config_home();            // $XDG_CONFIG_HOME or ~/.config
std::string data_home();              // $XDG_DATA_HOME or ~/.local/share
std::string runtime_dir();            // $XDG_RUNTIME_DIR or /run/user/<uid>
std::string env(const char *name, std::string_view def = "");
bool read_file(const std::string &path, std::string &out, size_t max = 64u << 20);
std::string read_file(const std::string &path);              // "" when missing
bool write_file(const std::string &path, std::string_view data, int mode = 0644);   // tmp + rename
bool exists(const std::string &path);
bool is_dir(const std::string &path);
bool is_file(const std::string &path);
bool mkdirs(const std::string &path, int mode = 0755);
std::vector<std::string> list_dir(const std::string &dir);   // names, sorted, no . ..
std::vector<std::string> glob_ext(const std::string &dir, std::string_view suffix);   // sorted full paths ending in suffix
std::string basename(std::string_view p);
std::string dirname(std::string_view p);
std::string expand_user(std::string_view p);                 // "~/x" -> $HOME/x

std::string strip(std::string_view s);
std::string lower(std::string_view s);
bool starts(std::string_view s, std::string_view p);
bool ends(std::string_view s, std::string_view p);
std::vector<std::string> split(std::string_view s, char sep, bool skip_empty = false);
std::vector<std::string> split_ws(std::string_view s);       // Python str.split()
std::vector<std::string> lines(std::string_view s);          // splitlines()
std::string join(const std::vector<std::string> &v, std::string_view sep);
std::string replace_all(std::string s, std::string_view from, std::string_view to);
bool contains(std::string_view s, std::string_view part);
std::string fmt(const char *f, ...) __attribute__((format(printf, 1, 2)));
// shell-quote for sh -c
std::string shq(std::string_view s);

} // namespace sk
