// 하는 일: 메모장의 C++ 판 (libdelayui). 탭, 파일/편집/보기 메뉴, 찾기/바꾸기(대소문자, 정규식), 줄 이동, 시간/날짜,
//          확대/축소, 자동 줄 바꿈, 상태 표시줄, 줄 끝 형식(LF/CRLF/CR)과 인코딩(UTF-8, UTF-8 BOM, UTF-16, EUC-KR),
//          큰 파일은 일꾼 스레드에서 읽기, 탭 상태와 저장 안 한 글을 다음 실행에 되살리기, 한 개만 켜기.
//          파이썬 판(apps/notepad)과 같은 세션 파일(~/.local/share/delayos/notepad/session.json)과 소켓을 써요.
// 부르는 곳: /usr/bin/delay-notepad (설치돼 있으면 이걸 실행해요; DELAY_APPS_PY=1 이면 파이썬 판).
#include "../common/syskit.h"
#include "../common/uikit.h"
#include "core/loop.h"
#include "ui/app.h"
#include "ui/controls.h"
#include "ui/edit.h"
#include "ui/portal.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "wl/wl.h"
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <iconv.h>
#include <regex.h>
#include <sys/stat.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>

using namespace ds;
using namespace ds::ui;
using TT = ds::theme::T;

namespace {

constexpr const char *kAppId = "org.delayos.Notepad";
constexpr size_t kBigFile = 1000000;     // bytes: read in a thread; unsaved text above this goes to a stash file
constexpr float kBaseFont = 14;

const TT &th() { return theme::get(); }
std::string tr(std::string_view ko) { return sk::tr(ko); }
std::string arg(std::string s, const std::string &a1, const std::string &a2 = {}) {
    s = sk::replace_all(std::move(s), "%1", a1);
    return sk::replace_all(std::move(s), "%2", a2);
}

std::string data_dir() { return sk::data_home() + "/delayos/notepad"; }
std::string session_path() { return data_dir() + "/session.json"; }
std::string stash_path(const std::string &key) {
    std::string k;
    for (char c : key) if (std::isalnum(uint8_t(c)) && k.size() < 40) k += c;
    return data_dir() + "/stash-" + k + ".txt";
}
std::string local_path(const std::string &p) {
    if (sk::starts(p, "file:")) { std::string l = portal::uri_to_path(p); return l.empty() ? p : l; }
    return p;
}
std::string abs_path(const std::string &p) {
    if (p.find("://") != std::string::npos || p.empty() || p[0] == '/') return p;
    char buf[4096];
    if (!getcwd(buf, sizeof buf)) return p;
    return std::string(buf) + "/" + p;
}
long long file_size(const std::string &p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0 ? (long long)st.st_size : -1;
}
std::string new_uid() {
    static unsigned n = 0;
    return sk::fmt("%lx%x%x", (long)time(nullptr), unsigned(getpid()) & 0xffff, ++n);
}

// ---------------------------------------------------------------- encodings (as main.py _decode / writeFile)
bool valid_utf8(std::string_view s) {
    size_t i = 0, n = s.size();
    const auto *u = reinterpret_cast<const uint8_t *>(s.data());
    while (i < n) {
        uint8_t c = u[i];
        if (c < 0x80) { i++; continue; }
        int len = c >= 0xF0 && c <= 0xF4 ? 4 : c >= 0xE0 ? 3 : c >= 0xC2 && c < 0xE0 ? 2 : 0;
        if (!len || i + size_t(len) > n) return false;
        for (int k = 1; k < len; k++) if ((u[i + size_t(k)] & 0xC0) != 0x80) return false;
        if (len == 3 && c == 0xE0 && u[i + 1] < 0xA0) return false;
        if (len == 3 && c == 0xED && u[i + 1] >= 0xA0) return false;
        if (len == 4 && c == 0xF0 && u[i + 1] < 0x90) return false;
        if (len == 4 && c == 0xF4 && u[i + 1] >= 0x90) return false;
        i += size_t(len);
    }
    return true;
}
// iconv one way; false when a character cannot be converted (bad = its offset in the input)
bool conv(const char *to, const char *from, std::string_view in, std::string &out, size_t *bad = nullptr) {
    iconv_t cd = iconv_open(to, from);
    if (cd == (iconv_t)-1) return false;
    out.clear();
    out.resize(in.size() * 2 + 16);
    char *ip = const_cast<char *>(in.data());
    size_t il = in.size();
    size_t used = 0;
    bool ok = true;
    while (il > 0) {
        char *op = out.data() + used;
        size_t ol = out.size() - used;
        size_t r = iconv(cd, &ip, &il, &op, &ol);
        used = size_t(op - out.data());
        if (r == size_t(-1)) {
            if (errno == E2BIG) { out.resize(out.size() * 2); continue; }
            ok = false;
            if (bad) *bad = size_t(ip - in.data());
            break;
        }
    }
    iconv(cd, nullptr, nullptr, nullptr, nullptr);
    iconv_close(cd);
    out.resize(used);
    return ok;
}
void decode(const std::string &raw, std::string &text, std::string &enc) {
    if (raw.size() >= 3 && raw.compare(0, 3, "\xEF\xBB\xBF") == 0 && valid_utf8(std::string_view(raw).substr(3))) {
        text = raw.substr(3); enc = "UTF-8 BOM"; return;
    }
    if (valid_utf8(raw)) { text = raw; enc = "UTF-8"; return; }
    if (raw.size() >= 2 && ((uint8_t(raw[0]) == 0xFF && uint8_t(raw[1]) == 0xFE) || (uint8_t(raw[0]) == 0xFE && uint8_t(raw[1]) == 0xFF))
        && conv("UTF-8", "UTF-16", raw, text)) { enc = "UTF-16"; return; }
    if (conv("UTF-8", "CP949", raw, text)) { enc = "ANSI (EUC-KR)"; return; }
    conv("UTF-8", "ISO-8859-1", raw, text);
    enc = "ANSI";
}
struct ReadResult { bool ok = false; std::string text, eol = "LF", enc = "UTF-8", error; };
ReadResult read_doc(const std::string &path) {
    ReadResult r;
    std::string raw;
    errno = 0;
    if (!sk::read_file(path, raw, size_t(4) << 30)) { r.error = std::strerror(errno ? errno : ENOENT); return r; }
    decode(raw, r.text, r.enc);
    raw.clear();
    raw.shrink_to_fit();
    if (r.text.find("\r\n") != std::string::npos) r.eol = "CRLF";
    else if (r.text.find('\r') != std::string::npos) r.eol = "CR";
    if (r.eol != "LF") {
        std::string t;
        t.reserve(r.text.size());
        for (size_t i = 0; i < r.text.size(); i++) {
            if (r.text[i] == '\r') { t += '\n'; if (i + 1 < r.text.size() && r.text[i + 1] == '\n') i++; }
            else t += r.text[i];
        }
        r.text = std::move(t);
    }
    r.ok = true;
    return r;
}
// (text, eol, encoding) -> bytes; error says which character the encoding cannot hold
bool encode(const std::string &text, const std::string &eol, const std::string &enc, std::string &out, std::string &error) {
    std::string t;
    if (eol == "LF") t = text;
    else {
        const char *nl = eol == "CRLF" ? "\r\n" : "\r";
        t.reserve(text.size() + text.size() / 16);
        for (char c : text) { if (c == '\n') t += nl; else t += c; }
    }
    if (enc == "UTF-8") { out = std::move(t); return true; }
    if (enc == "UTF-8 BOM") { out = "\xEF\xBB\xBF" + t; return true; }
    const char *to = enc == "UTF-16" ? "UTF-16" : enc == "ANSI (EUC-KR)" ? "CP949" : "ISO-8859-1";
    size_t bad = 0;
    if (conv(to, "UTF-8", t, out, &bad)) return true;
    size_t e = bad;
    if (e < t.size()) { e++; while (e < t.size() && (uint8_t(t[e]) & 0xC0) == 0x80) e++; }
    // the text main.py shows (ENC_ERR); it has %s twice: the encoding, then the character
    error = tr("“%s”(으)로는 저장할 수 없는 문자(%s)가 있어요. 아래 인코딩을 UTF-8로 바꾼 뒤 저장하세요.");
    size_t p = error.find("%s");
    if (p != std::string::npos) error.replace(p, 2, enc);
    p = error.find("%s");
    if (p != std::string::npos) error.replace(p, 2, bad < t.size() ? t.substr(bad, e - bad) : "?");
    return false;
}
// write next to the file, then rename over it (keeps the old file when the write fails); the mode is kept
bool write_doc(const std::string &path, const std::string &data, std::string &error) {
    std::string tmp = path + ".delay-tmp";
    int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) { error = std::strerror(errno); return false; }
    size_t off = 0;
    while (off < data.size()) {
        ssize_t n = write(fd, data.data() + off, data.size() - off);
        if (n < 0) { if (errno == EINTR) continue; error = std::strerror(errno); close(fd); unlink(tmp.c_str()); return false; }
        off += size_t(n);
    }
    struct stat st;
    if (stat(path.c_str(), &st) == 0) fchmod(fd, st.st_mode & 07777);
    if (close(fd) != 0 || rename(tmp.c_str(), path.c_str()) != 0) { error = std::strerror(errno); unlink(tmp.c_str()); return false; }
    return true;
}
size_t count_chars(const std::string &s, size_t a, size_t b) {
    size_t n = 0;
    for (size_t i = a; i < b && i < s.size(); i++) n += (uint8_t(s[i]) & 0xC0) != 0x80;
    return n;
}

// ---------------------------------------------------------------- one tab
struct Doc {
    std::string title, path, eol = "LF", enc = "UTF-8", uid;
    bool dirty = false, pending = false;
    TextArea *ed = nullptr;
    int rev = 0, stashed_rev = 0;
    double stashed_at = 0;
};

class Root;
Root *g_root = nullptr;
void open_dialog();
Window *g_win = nullptr;

// ---------------------------------------------------------------- find bar (FindBar.qml)
class FindBar : public Box {
public:
    FindBar();
    TextField *find = nullptr, *repl = nullptr;
    Label *count = nullptr;
    Box *repl_row = nullptr;
    bool match_case = false, use_regex = false, replace_mode = false;
    std::vector<std::pair<size_t, size_t>> matches;
    int current = -1;
    TextArea *ed = nullptr;
    int refresh_timer = -1;
    void open(bool with_replace);
    void close();
    void recompute(bool select_nearest);
    void next(bool fwd);
    void replace_one();
    void replace_all();
    void edited() {
        if (!visible) return;
        if (refresh_timer >= 0) Loop::get().cancel(refresh_timer);
        refresh_timer = Loop::get().after(250, [this] { refresh_timer = -1; recompute(false); });
    }
    void attach(TextArea *e) {
        if (ed && ed != e) ed->set_marks({});
        ed = e;
        if (visible) recompute(false);
    }
    void paint(Canvas &c, const Rect &dirty) override {
        c.round(rect, TT::rSm, th().popupBg());
        c.border(rect, TT::rSm, 1, th().popupRim());
        Box::paint(c, dirty);
    }
    bool on_key(const KeyEvent &e) override {
        if (!e.pressed) return false;
        if (e.sym == XKB_KEY_Escape) { close(); return true; }
        // Tab goes between the two fields (not to the small buttons next to them)
        if ((e.sym == XKB_KEY_Tab || e.sym == XKB_KEY_ISO_Left_Tab) && !e.ctrl && repl_row->visible) {
            if (find->has_focus()) { repl->focus(); repl->select_all(); return true; }
            if (repl->has_focus()) { find->focus(); find->select_all(); return true; }
        }
        return false;
    }
private:
    void select_current();
    bool regex_matches(const std::string &t, std::vector<std::pair<size_t, size_t>> &out, std::vector<std::vector<std::pair<size_t, size_t>>> *groups = nullptr);
    std::string expand(const std::string &rep, const std::string &t, const std::vector<std::pair<size_t, size_t>> &g);
};

// ---------------------------------------------------------------- the window content
class Root : public Widget {
public:
    Root();
    std::vector<Doc> docs;
    int cur = 0;
    float zoom = 1.0f;
    bool wrap = true, status_bar = true;
    TabStrip *strip = nullptr;
    Box *menu_row = nullptr;
    Button *file_btn = nullptr, *edit_btn = nullptr, *view_btn = nullptr;
    IconButton *gear = nullptr;
    Widget *editors = nullptr;
    FindBar *findbar = nullptr;
    int session_timer = -1, status_timer = -1;
    // status bar values (computed after a short pause: counting a 50 MB text at every key would be slow)
    int st_line = 1, st_col = 1;
    size_t st_total = 0, st_sel = 0;

    TextArea *ed() { return cur >= 0 && cur < int(docs.size()) ? docs[size_t(cur)].ed : nullptr; }
    void arrange() override;
    void paint(Canvas &c, const Rect &dirty) override;

    void new_tab(const std::string &title = {}, const std::string &path = {}, const std::string &text = {},
                 const std::string &eol = "LF", const std::string &enc = "UTF-8", bool dirty = false, const std::string &uid = {});
    void open_path(std::string p);
    void open_later(const std::string &path, const Doc *t);
    void close_tab(int i, bool force);
    void save(int i, std::function<void()> then = {});
    void save_as(int i, std::function<void()> then = {});
    void save_all();
    void set_cur(int i);
    void tabs_changed();
    void title_changed();
    void insert_time_date();
    void set_zoom(float z);
    void set_wrap(bool on);
    void go_to_line();
    void save_session(bool force = false);
    bool restore_session();
    void session_soon() {
        if (session_timer >= 0) Loop::get().cancel(session_timer);
        session_timer = Loop::get().after(3000, [this] { session_timer = -1; save_session(); });
    }
    void status_soon() {
        if (status_timer >= 0) return;
        status_timer = Loop::get().after(40, [this] { status_timer = -1; compute_status(); });
    }
    void compute_status();
    void file_menu(float x, float y);
    void edit_menu(float x, float y);
    void view_menu(float x, float y);
    void settings_menu(float x, float y);
    bool key(const KeyEvent &e);
    int index_of(TextArea *e) const {
        for (size_t i = 0; i < docs.size(); i++) if (docs[i].ed == e) return int(i);
        return -1;
    }
    int index_of_uid(const std::string &u) const {
        for (size_t i = 0; i < docs.size(); i++) if (docs[i].uid == u) return int(i);
        return -1;
    }
private:
    TextArea *make_editor();
    Text st_texts_[6];
};

// ---------------------------------------------------------------- FindBar implementation
FindBar::FindBar() : Box(Column, 6) {
    padding(8);
    visible = false;
    fixed_w = 380;
    auto *row = add<Box>(Row, 4);
    find = row->add<TextField>(tr("찾기"), [this](const std::string &) { recompute(true); });
    find->stretch = 1;
    find->radius = 8;
    find->submitted = [this] { next(!mod_active("Shift")); };
    count = row->add<Label>("", float(TT::fsSmall));
    count->tone = Tone::Secondary;
    count->valign = Align::Center;
    auto *prev = row->add<IconButton>("chevron-up", [this] { next(false); }, tr("이전 찾기"));
    prev->box = 28;
    auto *nxt = row->add<IconButton>("chevron-down", [this] { next(true); }, tr("다음 찾기"));
    nxt->box = 28;
    auto *opts = row->add<IconButton>("settings", nullptr, tr("설정"));
    opts->box = 28;
    opts->clicked = [this, opts] {
        std::vector<MenuItem> m;
        MenuItem a; a.text = tr("대/소문자 구분"); a.checkable = true; a.checked = match_case;
        a.fn = [this] { match_case = !match_case; recompute(true); };
        MenuItem b; b.text = tr("정규식 사용"); b.checkable = true; b.checked = use_regex;
        b.fn = [this] { use_regex = !use_regex; recompute(true); };
        m.push_back(a); m.push_back(b);
        Menu::popup(g_win, opts->rect.x, opts->rect.y + opts->rect.h + 2, m, 180);
    };
    auto *x = row->add<IconButton>("x", [this] { close(); }, tr("닫기"));
    x->box = 28;
    repl_row = add<Box>(Row, 4);
    std::string rl = tr("찾기|바꾸기");
    std::string rword = rl.substr(rl.find('|') + 1);
    repl = repl_row->add<TextField>(rword);
    repl->stretch = 1;
    repl->radius = 8;
    repl->submitted = [this] { replace_one(); };
    auto *r1 = repl_row->add<Button>(rword, [this] { replace_one(); });
    r1->variant = Button::Ghost;
    auto *r2 = repl_row->add<Button>(tr("모두 바꾸기"), [this] { replace_all(); });
    r2->variant = Button::Ghost;
}
void FindBar::open(bool with_replace) {
    replace_mode = with_replace;
    repl_row->set_visible(with_replace);
    if (ed && ed->has_selection()) {
        std::string s = ed->selected();
        if (!s.empty() && s.size() < 200 && s.find('\n') == std::string::npos) find->set_text(s);
    }
    set_visible(true);
    relayout();
    find->focus();
    find->select_all();
    recompute(true);
}
void FindBar::close() {
    if (!visible) return;
    set_visible(false);
    matches.clear();
    current = -1;
    if (ed) { ed->set_marks({}); ed->focus(); }
    relayout();
}
bool FindBar::regex_matches(const std::string &t, std::vector<std::pair<size_t, size_t>> &out,
                            std::vector<std::vector<std::pair<size_t, size_t>>> *groups) {
    regex_t re;
    if (regcomp(&re, find->text().c_str(), REG_EXTENDED | REG_NEWLINE | (match_case ? 0 : REG_ICASE)) != 0) return false;
    regmatch_t m[10];
    size_t off = 0;
    while (off <= t.size() && out.size() < 200000) {
        int flags = off > 0 && t[off - 1] != '\n' ? REG_NOTBOL : 0;
        if (regexec(&re, t.c_str() + off, 10, m, flags) != 0) break;
        size_t a = off + size_t(m[0].rm_so), b = off + size_t(m[0].rm_eo);
        out.push_back({a, b});
        if (groups) {
            std::vector<std::pair<size_t, size_t>> g;
            for (int k = 0; k < 10; k++)
                g.push_back(m[k].rm_so < 0 ? std::pair<size_t, size_t>{0, 0} : std::pair<size_t, size_t>{off + size_t(m[k].rm_so), off + size_t(m[k].rm_eo)});
            groups->push_back(std::move(g));
        }
        off = b > a ? b : b + 1;   // an empty match moves on one byte
        while (off < t.size() && (uint8_t(t[off]) & 0xC0) == 0x80) off++;
    }
    regfree(&re);
    return true;
}
void FindBar::recompute(bool select_nearest) {
    matches.clear();
    current = -1;
    if (!ed) return;
    const std::string &t = ed->text();
    const std::string &n = find->text();
    if (!n.empty()) {
        if (use_regex) regex_matches(t, matches);
        else if (match_case) {
            for (size_t p = t.find(n); p != std::string::npos && matches.size() < 200000; p = t.find(n, p + n.size()))
                matches.push_back({p, p + n.size()});
        } else {
            std::string lt = sk::lower(t), ln = sk::lower(n);
            for (size_t p = lt.find(ln); p != std::string::npos && matches.size() < 200000; p = lt.find(ln, p + ln.size()))
                matches.push_back({p, p + ln.size()});
        }
    }
    if (!matches.empty()) {
        size_t from = select_nearest ? std::min(ed->cursor(), ed->anchor()) : std::min(ed->cursor(), ed->anchor());
        current = 0;
        for (size_t i = 0; i < matches.size(); i++) if (matches[i].first >= from) { current = int(i); break; }
        if (select_nearest) select_current();
    }
    ed->set_marks(matches);
    count->set_text(matches.empty() ? (n.empty() ? "" : "0/0") : sk::fmt("%d/%zu", current + 1, matches.size()));
}
void FindBar::select_current() {
    if (!ed || current < 0 || current >= int(matches.size())) return;
    ed->select(matches[size_t(current)].first, matches[size_t(current)].second);
    count->set_text(sk::fmt("%d/%zu", current + 1, matches.size()));
}
void FindBar::next(bool fwd) {
    if (!ed) return;
    if (matches.empty()) { recompute(true); if (matches.empty()) return; }
    size_t a = std::min(ed->cursor(), ed->anchor()), b = std::max(ed->cursor(), ed->anchor());
    int n = int(matches.size());
    if (fwd) {
        current = 0;
        for (int i = 0; i < n; i++) if (matches[size_t(i)].first >= b && !(matches[size_t(i)].first == a && matches[size_t(i)].second == b)) { current = i; break; }
    } else {
        current = n - 1;
        for (int i = n - 1; i >= 0; i--) if (matches[size_t(i)].second <= a && !(matches[size_t(i)].first == a && matches[size_t(i)].second == b)) { current = i; break; }
    }
    select_current();
}
std::string FindBar::expand(const std::string &rep, const std::string &t, const std::vector<std::pair<size_t, size_t>> &g) {
    std::string out;
    for (size_t i = 0; i < rep.size(); i++) {
        if (rep[i] == '$' && i + 1 < rep.size()) {
            char c = rep[i + 1];
            if (c == '$') { out += '$'; i++; continue; }
            if (c == '&') { out += t.substr(g[0].first, g[0].second - g[0].first); i++; continue; }
            if (c >= '1' && c <= '9') { auto &x = g[size_t(c - '0')]; out += t.substr(x.first, x.second - x.first); i++; continue; }
        }
        out += rep[i];
    }
    return out;
}
void FindBar::replace_one() {
    if (!ed || ed->read_only) return;
    if (matches.empty()) { recompute(true); if (matches.empty()) return; }
    size_t a = std::min(ed->cursor(), ed->anchor()), b = std::max(ed->cursor(), ed->anchor());
    bool on_match = false;
    for (auto &m : matches) if (m.first == a && m.second == b) { on_match = true; break; }
    if (!on_match) { next(true); return; }
    std::string r = repl->text();
    if (use_regex) {
        std::vector<std::pair<size_t, size_t>> ms;
        std::vector<std::vector<std::pair<size_t, size_t>>> gs;
        std::string piece = ed->text().substr(a, b - a);
        regex_matches(piece, ms, &gs);
        if (!gs.empty() && gs[0][0].first == 0 && gs[0][0].second == piece.size()) r = expand(r, piece, gs[0]);
    }
    ed->replace_selection(r);
    recompute(false);
    next(true);
}
void FindBar::replace_all() {
    if (!ed || ed->read_only) return;
    recompute(false);
    if (matches.empty()) { g_win->toast(tr("바꿀 내용이 없어요."), "search"); return; }
    const std::string &t = ed->text();
    std::string out;
    out.reserve(t.size());
    size_t last = 0, n = 0;
    std::string r = repl->text();
    std::vector<std::pair<size_t, size_t>> ms;
    std::vector<std::vector<std::pair<size_t, size_t>>> gs;
    if (use_regex) regex_matches(t, ms, &gs);
    else ms = matches;
    for (size_t i = 0; i < ms.size(); i++) {
        out.append(t, last, ms[i].first - last);
        out += use_regex ? expand(r, t, gs[i]) : r;
        last = ms[i].second;
        n++;
    }
    out.append(t, last, std::string::npos);
    size_t cur = std::min(ed->cursor(), out.size());
    ed->select_all();
    ed->replace_selection(out);     // one undo step
    ed->go_to(cur);
    recompute(false);
    g_win->toast(arg(tr("%1개를 바꿨어요."), std::to_string(n)), "check");
}

// ---------------------------------------------------------------- Root implementation
Root::Root() {
    strip = add<TabStrip>();
    strip->tab_max_w = 180;
    strip->activated = [this](int i) { set_cur(i); if (ed()) ed()->focus(); };
    strip->close_requested = [this](int i) { close_tab(i, false); };
    strip->add_requested = [this] { new_tab(); };
    strip->move_requested = [this](int a, int b) {
        if (a < 0 || b < 0 || a >= int(docs.size()) || b >= int(docs.size())) return;
        Doc d = std::move(docs[size_t(a)]);
        docs.erase(docs.begin() + a);
        docs.insert(docs.begin() + b, std::move(d));
        if (cur == a) cur = b;
        else if (a < cur && b >= cur) cur--;
        else if (a > cur && b <= cur) cur++;
        tabs_changed();
    };
    menu_row = add<Box>(Box::Row, 2);
    menu_row->padding(5, 8);
    auto ghost = [this](const std::string &t) {
        auto *b = menu_row->add<Button>(t);
        b->variant = Button::Ghost;
        b->fixed_h = 28;
        b->valign = Align::Center;
        return b;
    };
    file_btn = ghost(tr("파일"));
    file_btn->clicked = [this] { file_menu(file_btn->rect.x, file_btn->rect.y + file_btn->rect.h + 2); };
    edit_btn = ghost(tr("편집"));
    edit_btn->clicked = [this] { edit_menu(edit_btn->rect.x, edit_btn->rect.y + edit_btn->rect.h + 2); };
    view_btn = ghost(tr("보기"));
    view_btn->clicked = [this] { view_menu(view_btn->rect.x, view_btn->rect.y + view_btn->rect.h + 2); };
    menu_row->add<Spacer>(0, 1);
    gear = menu_row->add<IconButton>("settings", nullptr, tr("설정"));
    gear->box = 28;
    gear->valign = Align::Center;
    gear->clicked = [this] { settings_menu(gear->rect.x + gear->rect.w - 220, gear->rect.y + gear->rect.h + 2); };
    editors = add<Widget>();
    findbar = add<FindBar>();
}

void Root::arrange() {
    float y = rect.y;
    strip->place({rect.x, y, rect.w, 36});
    y += 36;
    menu_row->place({rect.x, y, rect.w, 38});
    y += 38;
    float sh = status_bar ? 26 : 0;
    Rect er{rect.x, y, rect.w, std::max(0.f, rect.y + rect.h - y - sh)};
    editors->rect = er;
    // the text starts 14 px from the left and 12 px below the menu row (Editor.qml padding)
    Rect tr_{er.x + 10, er.y + 8, std::max(0.f, er.w - 10), std::max(0.f, er.h - 8)};
    for (auto &d : docs) if (d.ed) d.ed->place(tr_);
    if (findbar->visible) {
        Size s = preferred(findbar, findbar->fixed_w);
        findbar->place({rect.x + rect.w - 14 - s.w, y + 6, s.w, s.h});
    }
}

void Root::paint(Canvas &c, const Rect &dirty) {
    const TT &t = th();
    c.fill(rect, t.windowBg());
    paint_children(c, dirty);
    if (!status_bar) return;
    Rect sb{rect.x, rect.y + rect.h - 26, rect.w, 26};
    if (dirty.y + dirty.h <= sb.y) return;
    c.fill(sb, t.windowBg());
    c.fill({sb.x, sb.y, sb.w, 1}, t.divider());
    float s = c.scale();
    auto field = [&](Text &tx, const std::string &str, float x, bool right, float min_w, bool rule) -> float {
        tx.str = str;
        tx.size = TT::fsSmall;
        const TextLayout &l = tx.at(s);
        float w = std::max(min_w, l.width() + 28);
        float fx = right ? x - w : x;
        c.text(l, fx, std::round(sb.y + (26 - l.height()) / 2 + l.ascent()), t.text2());
        if (rule) c.fill({fx + w - 12, sb.y + 7, 1, 12}, t.divider());
        return w;
    };
    float x = sb.x + 14;
    x += field(st_texts_[0], arg(tr("줄 %1, 열 %2"), std::to_string(st_line), std::to_string(st_col)), x, false, 110, true);
    field(st_texts_[1], st_sel > 0 ? arg(tr("%1자 중 %2자"), std::to_string(st_total), std::to_string(st_sel))
                                   : arg(tr("%1자"), std::to_string(st_total)), x, false, 0, false);
    float r = sb.x + sb.w - 14;
    const Doc *d = docs.empty() ? nullptr : &docs[size_t(cur)];
    std::string enc = d ? d->enc : "UTF-8";
    std::string eol = !d || d->eol == "LF" ? "Unix (LF)" : d->eol == "CRLF" ? "Windows (CRLF)" : "Macintosh (CR)";
    r -= field(st_texts_[2], enc, r, true, 70, false);
    r -= field(st_texts_[3], eol, r, true, 110, true);
    field(st_texts_[4], std::to_string(int(std::lround(zoom * 100))) + "%", r, true, 60, true);
}

void Root::compute_status() {
    TextArea *e = ed();
    if (!e) { st_line = st_col = 1; st_total = st_sel = 0; }
    else {
        st_line = e->line();
        st_col = e->column();
        const std::string &t = e->text();
        st_total = count_chars(t, 0, t.size());
        size_t a = std::min(e->cursor(), e->anchor()), b = std::max(e->cursor(), e->anchor());
        st_sel = count_chars(t, a, b);
    }
    if (status_bar) update({rect.x, rect.y + rect.h - 26, rect.w, 26});
}

TextArea *Root::make_editor() {
    auto *e = editors->add<TextArea>();
    e->framed = false;
    e->wrap = wrap;
    e->font_size = std::round(kBaseFont * zoom);
    e->placeholder = "";
    e->changed = [this, e] {
        int i = index_of(e);
        if (i < 0) return;
        Doc &d = docs[size_t(i)];
        d.rev++;
        if (!d.dirty) { d.dirty = true; tabs_changed(); }
        if (findbar->ed == e) findbar->edited();
        session_soon();
        status_soon();
    };
    e->cursor_moved = [this, e] { if (e == ed()) status_soon(); };
    e->zoom_wheel = [this](float dy) { set_zoom(zoom + (dy < 0 ? 0.1f : -0.1f)); return true; };
    return e;
}

void Root::new_tab(const std::string &title, const std::string &path, const std::string &text, const std::string &eol,
                   const std::string &enc, bool dirty, const std::string &uid) {
    Doc d;
    d.title = title.empty() ? tr("제목 없음") : title;
    d.path = path;
    d.eol = eol.empty() ? "LF" : eol;
    d.enc = enc.empty() ? "UTF-8" : enc;
    d.dirty = dirty;
    d.uid = uid.empty() ? new_uid() : uid;
    d.ed = make_editor();
    d.ed->set_text(text);
    docs.push_back(std::move(d));
    set_cur(int(docs.size()) - 1);
    tabs_changed();
    if (ed()) ed()->focus();
}

void Root::open_path(std::string p) {
    p = local_path(p);
    for (size_t i = 0; i < docs.size(); i++) if (docs[i].path == p) { set_cur(int(i)); return; }
    long long size = file_size(p);
    if (size > (long long)kBigFile) { open_later(p, nullptr); return; }
    ReadResult r = read_doc(p);
    if (!r.ok) { g_win->toast(arg(tr("파일을 열 수 없어요: %1"), r.error), "x-circle"); return; }
    // reuse a single empty untitled tab
    if (docs.size() == 1 && docs[0].path.empty() && !docs[0].dirty && !docs[0].pending && docs[0].ed->text().empty()) {
        Doc &d = docs[0];
        d.title = sk::basename(p); d.path = p; d.eol = r.eol; d.enc = r.enc; d.dirty = false;
        d.ed->set_text(r.text);
        set_cur(0);
        tabs_changed();
        return;
    }
    new_tab(sk::basename(p), p, r.text, r.eol, r.enc, false);
}

// a big file: the tab is there at once, the file is read and decoded in a thread, the editor takes the text
// when it has arrived. Until then the tab cannot be typed into (and is never saved over the file).
void Root::open_later(const std::string &path, const Doc *t) {
    new_tab(t ? t->title : sk::basename(path), path, "", t ? t->eol : "LF", t ? t->enc : "UTF-8", false);
    Doc &d = docs.back();
    d.pending = true;
    d.ed->read_only = true;
    std::string uid = d.uid;
    g_win->toast(tr("파일을 여는 중이에요…"), "file-text");
    auto res = std::make_shared<ReadResult>();
    sk::work::run([res, path] { *res = read_doc(path); }, [this, res, uid] {
        int i = index_of_uid(uid);
        if (i < 0) return;
        Doc &d = docs[size_t(i)];
        d.pending = false;
        d.ed->read_only = false;
        if (!res->ok) {
            g_win->toast(arg(tr("파일을 열 수 없어요: %1"), res->error), "x-circle");
            close_tab(i, true);
            return;
        }
        d.eol = res->eol;
        d.enc = res->enc;
        d.dirty = false;
        d.ed->set_text(res->text);
        tabs_changed();
        status_soon();
    });
}

void Root::set_cur(int i) {
    if (docs.empty()) return;
    cur = std::clamp(i, 0, int(docs.size()) - 1);
    for (size_t k = 0; k < docs.size(); k++) docs[k].ed->set_visible(int(k) == cur);
    findbar->attach(ed());
    strip->current = cur;
    strip->changed();
    title_changed();
    status_soon();
    update();
}

void Root::tabs_changed() {
    strip->tabs.clear();
    for (auto &d : docs) { TabStrip::Tab t; t.title = d.title; t.dirty = d.dirty; t.glyph = "file-text"; strip->tabs.push_back(t); }
    strip->current = cur;
    strip->changed();
    title_changed();
    update();
}

void Root::title_changed() {
    std::string t = docs.empty() ? tr("제목 없음") : docs[size_t(cur)].title;
    if (g_win) g_win->set_title(t + tr(" - 메모장"));
}

void Root::close_tab(int i, bool force) {
    if (i < 0 || i >= int(docs.size())) return;
    Doc &d = docs[size_t(i)];
    if (!force && d.dirty && !d.ed->text().empty()) {
        set_cur(i);
        std::string uid = d.uid;
        Dialog::open(g_win, tr("메모장"), arg(tr("“%1”의 변경 내용을 저장할까요?"), d.title),
                     {tr("저장"), tr("저장 안 함"), tr("취소")}, [this, uid](int b) {
            int k = index_of_uid(uid);
            if (k < 0) return;
            if (b == 0) save(k, [this, uid] { int j = index_of_uid(uid); if (j >= 0) close_tab(j, true); });
            else if (b == 1) close_tab(k, true);
            else if (ed()) ed()->focus();
        }, 0, 2);
        return;
    }
    int new_cur = i < cur ? cur - 1 : std::min(cur, int(docs.size()) - 2);
    if (findbar->ed == d.ed) findbar->ed = nullptr;
    editors->remove(d.ed);
    docs.erase(docs.begin() + i);
    if (docs.empty()) { save_session(true); app::quit(0); return; }
    set_cur(std::max(0, new_cur));
    tabs_changed();
    save_session();
}

void Root::save(int i, std::function<void()> then) {
    if (i < 0 || i >= int(docs.size())) return;
    Doc &d = docs[size_t(i)];
    if (d.pending) { g_win->toast(tr("아직 파일을 여는 중이에요. 다 열린 뒤에 저장하세요."), "x-circle"); return; }
    if (d.path.empty()) { save_as(i, std::move(then)); return; }
    std::string data, err;
    if (!encode(d.ed->text(), d.eol, d.enc, data, err) || !write_doc(d.path, data, err)) {
        g_win->toast(arg(tr("저장하지 못했어요: %1"), err), "x-circle");
        return;
    }
    d.dirty = false;
    tabs_changed();
    g_win->toast(tr("저장했어요."), "check");
    save_session();
    if (then) then();
}

void Root::save_as(int i, std::function<void()> then) {
    if (i < 0 || i >= int(docs.size())) return;
    if (docs[size_t(i)].pending) { g_win->toast(tr("아직 파일을 여는 중이에요. 다 열린 뒤에 저장하세요."), "x-circle"); return; }
    portal::ChooserOptions o;
    o.title = tr("다른 이름으로 저장");
    o.save = true;
    const Doc &d = docs[size_t(i)];
    if (!d.path.empty()) { o.current_folder = sk::dirname(d.path); o.current_name = sk::basename(d.path); }
    else {
        std::string docs_dir = sk::pyout({"xdg-user-dir", "DOCUMENTS"}, 3);
        o.current_folder = docs_dir.empty() ? sk::home() : docs_dir;
        o.current_name = d.title == tr("제목 없음") ? tr("제목 없음.txt") : d.title;
        if (!sk::ends(o.current_name, ".txt") && o.current_name.find('.') == std::string::npos) o.current_name += ".txt";
    }
    o.filters = {{tr("텍스트 문서 (*.txt)"), {"*.txt"}}, {tr("모든 파일 (*)"), {"*"}}};
    std::string uid = d.uid;
    portal::choose_file(o, [this, uid, then](std::vector<std::string> uris) {
        int k = index_of_uid(uid);
        if (k < 0 || uris.empty()) return;
        std::string p = local_path(uris[0]);
        if (p.empty()) return;
        docs[size_t(k)].path = p;
        docs[size_t(k)].title = sk::basename(p);
        tabs_changed();
        save(k, then);
    });
}

void Root::save_all() {
    for (size_t i = 0; i < docs.size(); i++) if (docs[i].dirty && !docs[i].path.empty()) save(int(i));
}

void Root::insert_time_date() {
    TextArea *e = ed();
    if (!e || e->read_only) return;
    time_t now = time(nullptr);
    struct tm lt;
    localtime_r(&now, &lt);
    int h = lt.tm_hour % 12;
    if (h == 0) h = 12;
    std::string s = sk::fmt("%s %d:%02d %04d-%02d-%02d", lt.tm_hour < 12 ? tr("오전").c_str() : tr("오후").c_str(), h, lt.tm_min,
                            lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday);
    e->replace_selection(s);
}

void Root::set_zoom(float z) {
    zoom = std::clamp(std::round(z * 10) / 10, 0.5f, 4.0f);
    for (auto &d : docs) d.ed->set_font_size(std::round(kBaseFont * zoom));
    session_soon();
    status_soon();
}

void Root::set_wrap(bool on) {
    wrap = on;
    for (auto &d : docs) d.ed->set_wrap(on);
    session_soon();
}

void Root::go_to_line() {
    TextArea *e = ed();
    if (!e || docs[size_t(cur)].pending) return;
    int lines = e->line_count();
    auto *f = new TextField();
    f->set_text(std::to_string(e->line()));
    f->radius = 8;
    f->fixed_w = 300;
    f->purpose = 2;   // digits
    // digits only: typed or pasted letters are dropped at once ("3abc" was accepted; final ISO retest N8)
    f->changed = [f](const std::string &t) {
        std::string d;
        for (char ch : t) if (ch >= '0' && ch <= '9') d += ch;
        if (d != t) f->set_text(d);
    };
    auto go = [this, f, lines] {
        TextArea *e = ed();
        if (!e) return;
        int n = std::atoi(f->text().c_str());
        n = std::clamp(n < 1 ? 1 : n, 1, lines);
        e->go_to(e->line_start(n));
        e->focus();
    };
    Dialog *dlg = Dialog::open(g_win, tr("줄 이동"), arg(tr("이동할 줄 번호를 입력하세요. (1~%1)"), std::to_string(lines)),
                               {tr("이동"), tr("취소")}, [this, go](int b) { if (b == 0) go(); else if (ed()) ed()->focus(); }, 0, 1, f);
    dlg->width = 340;
    f->submitted = [dlg] { dlg->finish(0); };
    f->focus();
    f->select_all();
}

// ---------------------------------------------------------------- session (the same file and format as Main.qml)
void Root::save_session(bool force) {
    sk::Json out = sk::Json::obj();
    out.set("cur", cur);
    out.set("zoom", std::round(double(zoom) * 10) / 10);
    out.set("wrap", wrap);
    out.set("statusBar", status_bar);
    sk::Json tabs = sk::Json::arr();
    std::vector<std::string> keep;
    double now = double(Loop::now_us()) / 1000.0;
    for (auto &d : docs) {
        bool unsaved = (d.dirty || d.path.empty()) && !d.pending;
        sk::Json t = sk::Json::obj();
        t.set("title", d.title);
        t.set("path", d.path);
        t.set("dirty", d.dirty);
        t.set("eol", d.eol);
        t.set("encoding", d.enc);
        std::string stash;
        if (unsaved && d.ed->text().size() > kBigFile) {
            // a large unsaved text goes into a file of its own, only when it changed, at most every 30 s
            stash = d.uid;
            keep.push_back(stash);
            if (d.stashed_rev != d.rev && (force || now - d.stashed_at > 30000)) {
                sk::mkdirs(data_dir());
                std::string path = stash_path(stash), text = d.ed->text();
                if (force) sk::write_file(path, text);
                else sk::work::run([path, text] { sk::mkdirs(data_dir()); sk::write_file(path, text); }, [] {});
                d.stashed_rev = d.rev;
                d.stashed_at = now;
            } else if (d.stashed_rev != d.rev) session_soon();
            t.set("text", nullptr);
        } else if (unsaved) t.set("text", d.ed->text());
        else t.set("text", nullptr);
        t.set("stash", stash);
        t.set("cursor", (long long)d.ed->cursor());
        tabs.push(std::move(t));
    }
    out.set("tabs", std::move(tabs));
    sk::mkdirs(data_dir());
    sk::write_file(session_path(), out.dump());
    // stash files of tabs that are gone
    for (auto &n : sk::list_dir(data_dir())) {
        if (!sk::starts(n, "stash-") || !sk::ends(n, ".txt")) continue;
        bool used = false;
        for (auto &k : keep) if (sk::basename(stash_path(k)) == n) used = true;
        if (!used) unlink((data_dir() + "/" + n).c_str());
    }
}

bool Root::restore_session() {
    std::string raw = sk::read_file(session_path());
    if (raw.empty()) return false;
    sk::Json s = sk::Json::parse(raw);
    if (!s.is_obj()) return false;
    zoom = std::clamp(float(s["zoom"].d(1.0)), 0.5f, 4.0f);
    if (zoom <= 0) zoom = 1;
    wrap = s["wrap"].is_null() ? true : s["wrap"].b(true);
    status_bar = s["statusBar"].is_null() ? true : s["statusBar"].b(true);
    sk::Json tabs = s["tabs"];
    if (tabs.is_arr()) {
        for (auto &t : tabs.items()) {
            if (!t.is_obj()) continue;
            Doc meta;
            meta.title = t["title"].str();
            meta.path = t["path"].str();
            meta.eol = t["eol"].str("LF");
            meta.enc = t["encoding"].str("UTF-8");
            bool dirty = t["dirty"].b();
            bool has_text = t["text"].is_str();
            std::string text = t["text"].str();
            std::string stash = t["stash"].str(), uid;
            if (!stash.empty()) {
                std::string st;
                if (sk::read_file(stash_path(stash), st, size_t(4) << 30)) { text = std::move(st); has_text = true; uid = stash; }
            }
            if (!has_text && !meta.path.empty() && file_size(meta.path) > (long long)kBigFile) { open_later(meta.path, &meta); continue; }
            if (!has_text) {
                if (meta.path.empty()) continue;
                ReadResult r = read_doc(meta.path);
                if (!r.ok) continue;
                text = std::move(r.text);
            }
            if (meta.path.empty() && text.empty()) continue;
            new_tab(meta.title, meta.path, text, meta.eol, meta.enc, dirty, uid);
            long long c = t["cursor"].i(0);
            if (c > 0) docs.back().ed->go_to(size_t(c));
        }
    }
    if (!docs.empty()) set_cur(std::min(int(s["cur"].i(0)), int(docs.size()) - 1));
    return !docs.empty();
}

// ---------------------------------------------------------------- menus (Main.qml fileMenu / editMenu / viewMenu / settingsMenu)
MenuItem item(const std::string &text, const char *glyph, const char *key, std::function<void()> fn, bool enabled = true) {
    MenuItem m;
    m.text = text; m.glyph = glyph ? glyph : ""; m.shortcut = key ? key : ""; m.fn = std::move(fn); m.enabled = enabled;
    return m;
}
MenuItem check(const std::string &text, bool on, std::function<void()> fn) {
    MenuItem m; m.text = text; m.checkable = true; m.checked = on; m.fn = std::move(fn); return m;
}
void Root::file_menu(float x, float y) {
    std::vector<MenuItem> m;
    m.push_back(item(tr("새 탭"), "file-plus", "Ctrl+N", [this] { new_tab(); }));
    m.push_back(item(tr("열기…"), "folder-open", "Ctrl+O", [] { open_dialog(); }));
    m.push_back(MenuItem::sep());
    m.push_back(item(tr("저장"), "save", "Ctrl+S", [this] { save(cur); }));
    m.push_back(item(tr("다른 이름으로 저장…"), "edit", "Ctrl+Shift+S", [this] { save_as(cur); }));
    m.push_back(item(tr("모두 저장"), "archive", "Ctrl+Alt+S", [this] { save_all(); }));
    m.push_back(MenuItem::sep());
    m.push_back(item(tr("탭 닫기"), "x", "Ctrl+W", [this] { close_tab(cur, false); }));
    m.push_back(item(tr("창 닫기"), "window", "Ctrl+Shift+W", [] { g_win->close(); }));
    Menu::popup(g_win, x, y, m);
}
void Root::edit_menu(float x, float y) {
    TextArea *e = ed();
    bool sel = e && e->has_selection();
    std::string fr = tr("찾기|바꾸기");
    std::vector<MenuItem> m;
    m.push_back(item(tr("실행 취소"), "undo", "Ctrl+Z", [this] { if (ed()) ed()->undo(); }, e && e->can_undo()));
    m.push_back(item(tr("다시 실행"), "redo", "Ctrl+Y", [this] { if (ed()) ed()->redo(); }, e && e->can_redo()));
    m.push_back(MenuItem::sep());
    m.push_back(item(tr("잘라내기"), "scissors", "Ctrl+X", [this] { if (ed()) ed()->cut(); }, sel));
    m.push_back(item(tr("복사"), "copy", "Ctrl+C", [this] { if (ed()) ed()->copy(); }, sel));
    m.push_back(item(tr("붙여넣기"), "clipboard", "Ctrl+V", [this] { if (ed()) ed()->paste(); }, !!e));
    m.push_back(MenuItem::sep());
    m.push_back(item(tr("찾기"), "search", "Ctrl+F", [this] { findbar->open(false); relayout(); }));
    m.push_back(item(tr("다음 찾기"), "arrow-down", "F3", [this] { if (findbar->visible) findbar->next(true); else { findbar->open(false); relayout(); } }));
    m.push_back(item(tr("이전 찾기"), "arrow-up", "Shift+F3", [this] { if (findbar->visible) findbar->next(false); else { findbar->open(false); relayout(); } }));
    m.push_back(item(fr.substr(fr.find('|') + 1), "regex", "Ctrl+H", [this] { findbar->open(true); relayout(); }));
    m.push_back(item(tr("줄 이동…"), "arrow-right", "Ctrl+G", [this] { go_to_line(); }));
    m.push_back(MenuItem::sep());
    m.push_back(item(tr("모두 선택"), "check", "Ctrl+A", [this] { if (ed()) ed()->select_all(); }));
    m.push_back(item(tr("시간/날짜"), "clock", "F5", [this] { insert_time_date(); }));
    Menu::popup(g_win, x, y, m);
}
void Root::view_menu(float x, float y) {
    MenuItem z;
    z.text = tr("확대/축소");
    z.sub.push_back(item(tr("확대"), "zoom-in", tr("Ctrl+더하기").c_str(), [this] { set_zoom(zoom + 0.1f); }));
    z.sub.push_back(item(tr("축소"), "zoom-out", tr("Ctrl+빼기").c_str(), [this] { set_zoom(zoom - 0.1f); }));
    z.sub.push_back(item(tr("기본 확대/축소 복원"), "search", "Ctrl+0", [this] { set_zoom(1.0f); }));
    std::vector<MenuItem> m;
    m.push_back(z);
    m.push_back(check(tr("상태 표시줄"), status_bar, [this] { status_bar = !status_bar; relayout(); update(); session_soon(); }));
    m.push_back(check(tr("자동 줄 바꿈"), wrap, [this] { set_wrap(!wrap); }));
    Menu::popup(g_win, x, y, m);
}
void Root::settings_menu(float x, float y) {
    std::vector<MenuItem> m;
    m.push_back(check(tr("자동 줄 바꿈"), wrap, [this] { set_wrap(!wrap); }));
    m.push_back(check(tr("상태 표시줄"), status_bar, [this] { status_bar = !status_bar; relayout(); update(); session_soon(); }));
    m.push_back(MenuItem::sep());
    const Doc *d = docs.empty() ? nullptr : &docs[size_t(cur)];
    auto set_eol = [this](const char *v) { return [this, v] { if (docs.empty()) return; Doc &d = docs[size_t(cur)]; if (d.eol != v) { d.eol = v; d.dirty = true; tabs_changed(); session_soon(); } }; };
    auto set_enc = [this](const char *v) { return [this, v] { if (docs.empty()) return; Doc &d = docs[size_t(cur)]; if (d.enc != v) { d.enc = v; d.dirty = true; tabs_changed(); session_soon(); } }; };
    MenuItem eol;
    eol.text = tr("줄 끝 형식");
    eol.sub.push_back(check("Unix (LF)", d && d->eol == "LF", set_eol("LF")));
    eol.sub.push_back(check("Windows (CRLF)", d && d->eol == "CRLF", set_eol("CRLF")));
    eol.sub.push_back(check("Macintosh (CR)", d && d->eol == "CR", set_eol("CR")));
    MenuItem enc;
    enc.text = tr("인코딩");
    enc.sub.push_back(check("UTF-8", d && d->enc == "UTF-8", set_enc("UTF-8")));
    enc.sub.push_back(check("UTF-8 BOM", d && d->enc == "UTF-8 BOM", set_enc("UTF-8 BOM")));
    enc.sub.push_back(check("UTF-16", d && d->enc == "UTF-16", set_enc("UTF-16")));
    enc.sub.push_back(check("ANSI (EUC-KR)", d && d->enc == "ANSI (EUC-KR)", set_enc("ANSI (EUC-KR)")));
    m.push_back(eol);
    m.push_back(enc);
    Menu::popup(g_win, std::max(rect.x + 4, x), y, m);
}

void open_dialog() {
    portal::ChooserOptions o;
    o.title = tr("열기");
    o.multiple = true;
    std::string docs_dir = sk::pyout({"xdg-user-dir", "DOCUMENTS"}, 3);
    o.current_folder = docs_dir.empty() ? sk::home() : docs_dir;
    o.filters = {{tr("텍스트 문서 (*.txt)"), {"*.txt"}}, {tr("모든 파일 (*)"), {"*"}}};
    portal::choose_file(o, [](std::vector<std::string> uris) {
        for (auto &u : uris) { std::string p = local_path(u); if (!p.empty()) g_root->open_path(p); }
    });
}

// window shortcuts (Main.qml Shortcut { … })
bool Root::key(const KeyEvent &e) {
    if (!e.pressed) return false;
    xkb_keysym_t s = e.sym;
    if (s >= XKB_KEY_A && s <= XKB_KEY_Z) s = s - XKB_KEY_A + XKB_KEY_a;
    if (e.ctrl && !e.alt) {
        switch (s) {
        case XKB_KEY_n: case XKB_KEY_t: new_tab(); return true;
        case XKB_KEY_o: open_dialog(); return true;
        case XKB_KEY_s: if (e.shift) save_as(cur); else save(cur); return true;
        case XKB_KEY_w: if (e.shift) g_win->close(); else close_tab(cur, false); return true;
        case XKB_KEY_Tab: case XKB_KEY_ISO_Left_Tab:
            if (!docs.empty()) set_cur(e.shift || s == XKB_KEY_ISO_Left_Tab ? (cur - 1 + int(docs.size())) % int(docs.size()) : (cur + 1) % int(docs.size()));
            if (ed()) ed()->focus();
            return true;
        case XKB_KEY_f: findbar->open(false); relayout(); return true;
        case XKB_KEY_h: findbar->open(true); relayout(); return true;
        case XKB_KEY_g: go_to_line(); return true;
        case XKB_KEY_y: if (ed()) ed()->redo(); return true;
        case XKB_KEY_equal: case XKB_KEY_plus: case XKB_KEY_KP_Add: set_zoom(zoom + 0.1f); return true;
        case XKB_KEY_minus: case XKB_KEY_KP_Subtract: set_zoom(zoom - 0.1f); return true;
        case XKB_KEY_0: case XKB_KEY_KP_0: set_zoom(1.0f); return true;
        default: break;
        }
    }
    if (e.ctrl && e.alt && s == XKB_KEY_s) { save_all(); return true; }
    if (s == XKB_KEY_F5) { insert_time_date(); return true; }
    if (s == XKB_KEY_F3) {
        if (!findbar->visible) { findbar->open(false); relayout(); }
        else findbar->next(!e.shift);
        return true;
    }
    if (s == XKB_KEY_Escape && findbar->visible) { findbar->close(); return true; }
    return false;
}

} // namespace

int main(int argc, char **argv) {
    std::vector<std::string> files;
    for (int i = 1; i < argc; i++) if (argv[i][0] != '-') files.push_back(abs_path(argv[i]));
    // already open: the files go to the running instance (Python's instance.py speaks the same)
    if (sk::instance::forward(kAppId, files)) return 0;
    if (!app::init(argc, argv, nullptr)) return 1;
    // 980 x 640, kept inside a small screen (150 % on 1280x800 = 853x533 logical; the status bar was off-screen)
    int ww = 980, wh = 640, min_w = 520, min_h = 260;
    for (auto *o : Wl::get().outputs)
        if (o->lh > 0) { ww = std::min(ww, o->lw - 40); wh = std::min(wh, o->lh - 48 - 40); break; }
    ww = std::max(ww, min_w);
    wh = std::max(wh, min_h);
    auto *w = new Window(tr("제목 없음") + tr(" - 메모장"), kAppId, ww, wh);
    g_win = w;
    w->set_min_size(min_w, min_h);
    w->remember_size(kAppId);
    auto *root = new Root;
    g_root = root;
    w->set_root(root);
    w->on_key = [root](const KeyEvent &e) { return root->key(e); };
    w->on_close = [root] { root->save_session(true); return true; };
    w->on_files_dropped = [root](const std::vector<std::string> &uris) {
        for (auto &u : uris) { std::string p = local_path(u); if (!p.empty() && p[0] == '/') root->open_path(p); }
    };
    sk::instance::listen(kAppId, [root, w](std::vector<std::string> args, std::string token) {
        if (args.empty()) root->new_tab();
        else for (auto &a : args) root->open_path(a);
        w->activate(token);
    });
    root->restore_session();
    for (auto &f : files) root->open_path(f);
    if (root->docs.empty()) root->new_tab();
    root->set_zoom(root->zoom);
    w->show();
    if (root->ed()) root->ed()->focus();
    int rc = app::run();
    root->save_session(true);
    sk::instance::release();
    return rc;
}
