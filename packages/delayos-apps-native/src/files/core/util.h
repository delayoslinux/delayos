// 하는 일: 파일 탐색기 C++ 뒷단(core/)이 같이 쓰는 작은 도구예요: 파이썬식 % 서식, 경로 다루기(os.path 와 같게),
//          크기·날짜 글자, 오류 글자(errno → 한국어 원문), 명령 실행. 번역과 JSON 은 공용 syskit(sk::)을 써요.
//          화면(libdelayui)과는 상관없어요.
// 부르는 곳: src/files/core/*.cpp, 화면 쪽(S2)은 human_size / human_time / display_name 을 그대로 써요.
#pragma once
#include "../../common/syskit.h"

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace dsf::core {

// ---------------------------------------------------------------- i18n
// Korean source text in, the UI-language text out (sk::tr: the /usr/share/delayos/i18n/<lang>.json chain)
inline std::string tr(std::string_view ko) { return sk::tr(ko); }
inline std::string locale_code() { return sk::locale_code(); }
using Json = sk::Json;

// Python "%" formatting for the translated texts: %s %d %02d %.1f %.0f %% and %(name)s / %(name)d / %(name)02d.
struct Arg {
    enum K { S, I, F } k;
    std::string s; int64_t i = 0; double f = 0;
    Arg(const char *v) : k(S), s(v) {}
    Arg(std::string v) : k(S), s(std::move(v)) {}
    Arg(std::string_view v) : k(S), s(v) {}
    Arg(int v) : k(I), i(v) {}
    Arg(long v) : k(I), i(v) {}
    Arg(long long v) : k(I), i(v) {}
    Arg(unsigned v) : k(I), i(v) {}
    Arg(unsigned long v) : k(I), i((int64_t)v) {}
    Arg(unsigned long long v) : k(I), i((int64_t)v) {}
    Arg(double v) : k(F), f(v) {}
};
std::string josa(std::string s);
std::string pyfmt(std::string_view f, const std::vector<Arg> &pos);
std::string pyfmt_named(std::string_view f, const std::map<std::string, Arg, std::less<>> &named);

// ---------------------------------------------------------------- paths (os.path semantics)
std::string home();
std::string env(const char *name, std::string_view def = "");
std::string xdg(const char *var, const char *under_home);       // $VAR or ~/under_home
std::string basename(std::string_view p);                          // os.path.basename
std::string dirname(std::string_view p);                           // os.path.dirname
std::string rstrip_slash(std::string_view p);                      // p.rstrip("/")
std::string join(std::string_view a, std::string_view b);          // os.path.join (b relative)
std::string abspath(std::string_view p);                           // os.path.abspath (normpath, no symlinks)
std::string normpath(std::string_view p);
std::pair<std::string, std::string> splitext(std::string_view name);   // os.path.splitext
bool lexists(const std::string &p);
bool exists(const std::string &p);                                 // follows symlinks
bool is_dir(const std::string &p);                                 // follows symlinks
bool is_link(const std::string &p);
bool is_real_dir(const std::string &p);                            // dir and not a symlink
bool starts(std::string_view s, std::string_view p);
bool ends(std::string_view s, std::string_view p);
std::string lower_ascii(std::string_view s);
std::string strip(std::string_view s);
std::vector<std::string> split(std::string_view s, char sep);
std::vector<std::string> list_dir(const std::string &dir, bool *ok = nullptr);   // names, unsorted, no . ..
bool read_file(const std::string &path, std::string &out, size_t max = 64u << 20);
bool write_file_atomic(const std::string &path, std::string_view data, int mode = 0644);
bool makedirs(const std::string &path, int mode = 0777);           // os.makedirs(exist_ok=True)
std::string url_quote(std::string_view s, std::string_view safe = "/");   // urllib.parse.quote
std::string url_unquote(std::string_view s);
std::string file_uri(const std::string &path);                     // QUrl::fromLocalFile, FullyEncoded
std::string md5_hex(std::string_view data);

// The error of an operation: errno (0 for our own messages) and the text to show. The text is always a Korean
// source text through tr(), never the C library's strerror (Python showed e.strerror in English).
struct Error {
    int no = 0;
    std::string msg;          // translated text: errtext(no), or our own message
    std::string filename;     // the file it is about, when known
    bool cancelled = false;   // the user cancelled (no message)
    explicit operator bool() const { return no != 0 || !msg.empty() || cancelled; }
    static Error sys(int e, std::string file = {});
    static Error text(std::string m) { Error e; e.msg = std::move(m); return e; }
    // with the file name: "“name”: text" (the copy / move result, as Python), else the text alone
    std::string shown() const;
};
std::string errtext(int e);       // errno -> a Korean source text, translated

// ---------------------------------------------------------------- human texts (main.py human_size / human_time)
std::string human_size(int64_t n);
std::string human_time(double ts, bool long_form = false);
std::string group_digits(int64_t n);                               // format(n, ",")

// ---------------------------------------------------------------- places (main.py SPECIAL / display_name)
struct Special { std::string path, name, glyph; };
const std::vector<Special> &specials();                           // 내 파일 first, then Desktop..Videos (dedup)
std::string display_name(const std::string &path);
inline constexpr const char *TRASH_URL = "trash:/";

// ---------------------------------------------------------------- processes
struct Proc { int rc = -1; std::string out, err; bool started = false, timed_out = false; };
// argv run with stdin /dev/null, stdout and stderr captured, killed after timeout_s (rc -1, timed_out).
Proc run(const std::vector<std::string> &argv, int timeout_s);
// fork + setsid + exec, stdio to /dev/null, no wait (Popen start_new_session=True). false when exec failed.
bool spawn_detached(const std::vector<std::string> &argv, int *exec_errno = nullptr, bool quiet = true, const std::string &cwd = {});
bool which(std::string_view bin);

} // namespace dsf::core
