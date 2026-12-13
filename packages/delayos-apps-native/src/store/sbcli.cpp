// 하는 일: 스토어 C++ 뒷단을 창 없이 불러 결과를 JSON 으로 찍는 시험 도구예요 (파이썬 store 결과와 비교용).
//          store-sbcli storegames.view     store-sbcli storegames.search '["minecraft"]'     store-sbcli --list
// 부르는 곳: tests/storecmp.sh (VM 에서 파이썬 결과와 비교), 개발자.
#include <cstdio>
#include <cstring>
#include "storegames.h"

using sk::Json;
namespace {
struct Fn { const char *name; Json (*f)(const Json &); };
const Fn FNS[] = {
    {"storegames.view", [](const Json &) { return ds::store::games::view(); }},
    {"storegames.search", [](const Json &a) { return ds::store::games::search(a[(size_t)0].s()); }},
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
