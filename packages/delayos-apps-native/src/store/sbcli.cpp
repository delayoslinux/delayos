// 하는 일: 스토어 C++ 뒷단을 창 없이 불러 결과를 JSON 으로 찍는 시험 도구예요 (파이썬 store 결과와 비교용).
//          store-sbcli storegames.view     store-sbcli storegames.search '["minecraft"]'     store-sbcli --list
// 부르는 곳: tests/storecmp.sh (VM 에서 파이썬 결과와 비교), 개발자.
#include <cstdio>
#include <cstring>
#include "storegames.h"
#include "storeback.h"

using sk::Json;
namespace {
struct Fn { const char *name; Json (*f)(const Json &); };
const Fn FNS[] = {
    {"storegames.view", [](const Json &) { return ds::store::games::view(); }},
    {"storegames.search", [](const Json &a) { return ds::store::games::search(a[(size_t)0].s()); }},
    {"storeback.home", [](const Json &) { return ds::store::back::home(); }},
    {"storeback.category", [](const Json &a) { return ds::store::back::category(a[(size_t)0].s(), a.size() > 1 ? (int)a[(size_t)1].i() : 400); }},
    {"storeback.recommended", [](const Json &) { return ds::store::back::recommended(); }},
    {"storeback.search", [](const Json &a) { return ds::store::back::search(a[(size_t)0].s()); }},
    {"storeback.details", [](const Json &a) { return ds::store::back::details(a[(size_t)0].s()); }},
    {"storeback.installed_apps", [](const Json &) { return ds::store::back::installed_apps(); }},
    {"storeback.installed_ids", [](const Json &) { return ds::store::back::installed_ids(); }},
    {"storeback.online", [](const Json &) { return ds::store::back::online(); }},
    {"storeback.edition", [](const Json &) { return ds::store::back::edition(); }},
    {"storeback.engine_plan", [](const Json &a) { return ds::store::back::engine_plan(a[(size_t)0].s()); }},
    {"storeback.launch_argv", [](const Json &a) { return ds::store::back::launch_argv(a[(size_t)0].s(), a[(size_t)1].s(), a[(size_t)2].s()); }},
    {"storeback.status", [](const Json &) { return ds::store::back::status(); }},
    {"storegames.stats", [](const Json &) { return ds::store::games::stats(); }},
};
}

int main(int argc, char **argv) {
    if (argc < 2 || !strcmp(argv[1], "--list")) {
        for (auto &f : FNS) printf("%s\n", f.name);
        return argc < 2 ? 2 : 0;
    }
    Json args = Json::arr();
    if (argc > 2) {
        bool ok;
        args = Json::parse(argv[2], &ok);
        if (!ok || !args.is_arr()) { fprintf(stderr, "args must be a JSON array\n"); return 2; }
    }
    for (auto &f : FNS) {
        if (strcmp(f.name, argv[1])) continue;
        std::string o = f.f(args).dump();
        fwrite(o.data(), 1, o.size(), stdout);
        fputc('\n', stdout);
        return 0;
    }
    fprintf(stderr, "unknown function %s\n", argv[1]);
    return 2;
}
