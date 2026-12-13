// 하는 일: 설정 앱 C++ 뒷단을 창 없이 불러 결과를 JSON 으로 찍는 시험 도구예요 (파이썬 sb 결과와 비교용).
//          sbcli appearance.state            sbcli looks.set_font '["general","Noto Sans",10]'      sbcli --list
// 부르는 곳: tests/sbcmp.sh (VM 에서 파이썬 결과와 비교), 개발자.
#include <cstdio>
#include <cstring>
#include "sbkit.h"

using namespace ds::settings::sb;

int main(int argc, char **argv) {
    if (argc < 2 || !strcmp(argv[1], "--list")) {
        for (auto &n : fn_names()) printf("%s\n", n.c_str());
        return argc < 2 ? 2 : 0;
    }
    Fn f = find_fn(argv[1]);
    if (!f) { fprintf(stderr, "unknown function %s\n", argv[1]); return 2; }
    Json args = Json::arr();
    if (argc > 2) {
        bool ok;
        args = Json::parse(argv[2], &ok);
        if (!ok || !args.is_arr()) { fprintf(stderr, "args must be a JSON array\n"); return 2; }
    }
    std::string o = f(args).dump();
    fwrite(o.data(), 1, o.size(), stdout);
    fputc('\n', stdout);
    return 0;
}
