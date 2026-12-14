// 하는 일: registry.h 의 구현. 표 자체는 registry_data.inc (registry.js 에서 tools/gen-registry.pl 로 만들어요).
// 부르는 곳: app.cpp.
#include <algorithm>
#include "registry.h"
#include "../common/syskit.h"

namespace ds::settings::reg {
namespace {
#include "registry_data.inc"
}

const std::vector<NavDef> &nav() {
    static const std::vector<NavDef> v(std::begin(kNav), std::end(kNav));
    return v;
}
const PageDef *page(std::string_view id) {
    for (auto &p : kPages) if (id == p.id) return &p;
    return nullptr;
}
std::string title(std::string_view id) {
    const PageDef *p = page(id);
    return p ? sk::tr(p->title) : std::string();
}
// the page ids from the top-level page down to id (a subpage of a subpage has two parents: TM-28)
std::vector<std::string> chain(std::string_view id) {
    std::vector<std::string> v;
    for (const PageDef *p = page(id); p && v.size() < 8; p = *p->parent ? page(p->parent) : nullptr) v.insert(v.begin(), p->id);
    return v;
}
std::string top_of(std::string_view id) {
    auto v = chain(id);
    return v.empty() ? std::string() : v.front();
}
std::string crumb(std::string_view id) {
    std::string s;
    for (auto &c : chain(id)) s += (s.empty() ? "" : " › ") + title(c);
    return s;
}

Target resolve(std::string_view arg) {
    std::string a(arg);
    if (sk::starts(a, "delay-settings:")) a = a.substr(15);
    while (!a.empty() && a.front() == '/') a.erase(0, 1);
    while (!a.empty() && a.back() == '/') a.pop_back();
    Target t;
    size_t h = a.find('#');
    t.page = a.substr(0, h);
    if (h != std::string::npos) t.key = a.substr(h + 1);
    if (!page(t.page)) {
        for (auto &al : kAlias)
            if (t.page == al.name) {
                std::string_view tg = al.target;
                size_t k = tg.find('#');
                t.page = std::string(tg.substr(0, k));
                if (k != std::string_view::npos && t.key.empty()) t.key = std::string(tg.substr(k + 1));
                break;
            }
    }
    if (!page(t.page)) { t.page = "system"; t.key.clear(); }
    return t;
}

std::vector<Hit> search(std::string_view query) {
    std::vector<Hit> r;
    std::vector<int> rank;
    std::string q = sk::lower(sk::strip(query));
    if (q.empty()) return r;
    for (auto &row : kRows) {
        std::string t = row.translate ? sk::tr(row.title) : std::string(row.title);
        std::string lt = sk::lower(t);
        int k;
        if (lt == q) k = 0;                                   // the exact title first
        else if (sk::starts(lt, q)) k = 1;
        else if (sk::contains(lt, q)) k = 2;
        else if (sk::contains(sk::lower(row.keywords), q)) k = 3;
        else continue;
        r.push_back({t, row.page, row.key});
        rank.push_back(k);
    }
    std::vector<size_t> idx(r.size());
    for (size_t i = 0; i < idx.size(); i++) idx[i] = i;
    std::stable_sort(idx.begin(), idx.end(), [&](size_t a, size_t b) { return rank[a] < rank[b]; });
    std::vector<Hit> o;
    for (size_t i : idx) { o.push_back(r[i]); if (o.size() == 12) break; }
    return o;
}
} // namespace ds::settings::reg
