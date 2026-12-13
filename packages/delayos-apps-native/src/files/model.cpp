// 하는 일: model.h 의 구현: 홈 화면에 쓰는 빠른 액세스·최근 항목(recently-used.xbel)·인사말·날짜 (main.py 와 같은 규칙).
// 부르는 곳: meson 이 같이 빌드해요.
#include "model.h"
#include "core/info.h"
#include "core/mime.h"
#include <algorithm>
#include <ctime>
#include <pwd.h>
#include <regex>
#include <set>
#include <sys/stat.h>
#include <unistd.h>

namespace dsf {
using namespace core;

static std::string home_path() { const char *h = getenv("HOME"); return h && *h ? h : "/"; }

static std::string unquote(const std::string &s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size() + 0 && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) {
            o += char(strtol(s.substr(i + 1, 2).c_str(), nullptr, 16));
            i += 2;
        } else o += s[i];
    }
    return o;
}

static std::string sub(std::string s, const std::string &k, const std::string &v) {
    size_t p = s.find(k);
    if (p != std::string::npos) s.replace(p, k.size(), v);
    return s;
}

std::vector<QuickItem> Backend::quick_access() const {
    std::vector<QuickItem> v;
    for (const auto &s : specials()) v.push_back({s.name, s.path, s.glyph, s.path == home_path() ? tr("내 폴더") : tr("내 파일")});
    return v;
}

std::vector<RecentItem> Backend::recent() const {
    const char *xd = getenv("XDG_DATA_HOME");
    std::string f = (xd && *xd ? std::string(xd) : home_path() + "/.local/share") + "/recently-used.xbel", data;
    std::vector<std::pair<std::string, std::string>> out;
    if (sk::read_file(f, data)) {
        static const std::regex re(R"re(<bookmark href="([^"]+)"[^>]*modified="([^"]+)")re");
        const char *rt = getenv("XDG_RUNTIME_DIR");
        std::string rts = rt && *rt ? std::string(rt) : "/run/user";
        while (rts.size() > 1 && rts.back() == '/') rts.pop_back();
        std::vector<std::string> temp{rts + "/", "/tmp/", "/var/tmp/"};
        for (auto it = std::sregex_iterator(data.begin(), data.end(), re); it != std::sregex_iterator(); ++it) {
            std::string u = (*it)[1].str();
            if (u.compare(0, 7, "file://") != 0) continue;
            std::string p = unquote(u.substr(7));
            bool tmp = false;
            for (const auto &t : temp) if (p.compare(0, t.size(), t) == 0) tmp = true;
            if (!tmp) out.emplace_back((*it)[2].str(), p);
        }
    }
    std::sort(out.begin(), out.end(), std::greater<>());
    std::set<std::string> seen;
    std::vector<RecentItem> res;
    for (const auto &[m, p] : out) {
        if (!seen.insert(p).second) continue;
        struct stat st;
        if (stat(p.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) continue;
        std::string name = p.substr(p.rfind('/') + 1);
        RecentItem r;
        r.name = name; r.path = p;
        r.mtimeText = human_time(double(st.st_mtim.tv_sec) + st.st_mtim.tv_nsec / 1e9);
        r.icon = mime::icon_of(p, false, mime::for_name(name));
        r.isImage = info::is_image_name(p);
        res.push_back(r);
        if (res.size() >= 8) break;
    }
    return res;
}

std::string Backend::greeting() const {
    time_t t = time(nullptr);
    struct tm lt;
    localtime_r(&t, &lt);
    std::string full;
    if (passwd *pw = getpwuid(getuid())) {
        full = pw->pw_gecos ? pw->pw_gecos : "";
        full = full.substr(0, full.find(','));
        while (!full.empty() && isspace((unsigned char)full.back())) full.pop_back();
        size_t a = 0;
        while (a < full.size() && isspace((unsigned char)full[a])) a++;
        full = full.substr(a);
    }
    const char *u = getenv("USER");
    std::string name = full.empty() ? (u ? u : "") : full;
    std::string g = lt.tm_hour < 12 ? tr("좋은 아침이에요") : lt.tm_hour < 18 ? tr("좋은 오후예요") : tr("좋은 저녁이에요");
    return name.empty() ? g : sub(sub(tr("%s, %s님"), "%s", g), "%s", name);
}

std::string Backend::date_line() const {
    time_t t = time(nullptr);
    struct tm lt;
    localtime_r(&t, &lt);
    static const char *w[] = {"일요일", "월요일", "화요일", "수요일", "목요일", "금요일", "토요일"};
    return sub(sub(sub(tr("%(m)d월 %(d)d일 %(wd)s"), "%(m)d", std::to_string(lt.tm_mon + 1)), "%(d)d", std::to_string(lt.tm_mday)), "%(wd)s",
               tr(w[lt.tm_wday % 7]));
}
} // namespace dsf
