// 하는 일: 계산기 C++ 엔진(src/calc/engine.cpp)을 파이썬/QML 판과 비교하는 시험 도구예요. 한 줄에 시험 하나를
//          읽고 결과 한 줄을 써요. tests/calc-engine-cmp.py 가 같은 줄을 engine.js(qjs)와 main.py 에 주고 비교해요.
// 부르는 곳: tests/calc-engine-cmp.py (빌드 VM).
// Lines: F x | E tok… | X n | C cat v from to | D y m d y m d | A y m d dy dm dd | P bits tok… | R bits dec |
//        Q base bits text | N bits dec | T bits text      (numbers as text, ops as written, "_" = empty text)
#include "../src/calc/engine.h"
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

int main() {
    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::string cmd;
        in >> cmd;
        std::vector<std::string> a;
        for (std::string w; in >> w;) a.push_back(w == "_" ? "" : w);
        auto num = [](const std::string &s) { return std::strtod(s.c_str(), nullptr); };
        std::string out;
        if (cmd == "F") out = calc::fmt(num(a[0]));
        else if (cmd == "E") {
            std::vector<calc::Tok> t;
            for (auto &w : a) {
                if (w == "(") t.push_back(calc::Tok::open());
                else if (w == ")") t.push_back(calc::Tok::close());
                else if ((w[0] >= '0' && w[0] <= '9') || (w[0] == '-' && w.size() > 1)) t.push_back(calc::Tok::num(num(w)));
                else t.push_back(calc::Tok::oper(w));
            }
            out = calc::fmt(calc::evaluate(t));
        } else if (cmd == "X") out = calc::fmt(calc::factorial(num(a[0])));
        else if (cmd == "C") out = calc::fmt(calc::convert(std::atoi(a[0].c_str()), num(a[1]), std::atoi(a[2].c_str()), std::atoi(a[3].c_str())));
        else if (cmd == "D") {
            calc::Date x = calc::make_date(std::atoi(a[0].c_str()), std::atoi(a[1].c_str()), std::atoi(a[2].c_str()));
            calc::Date y = calc::make_date(std::atoi(a[3].c_str()), std::atoi(a[4].c_str()), std::atoi(a[5].c_str()));
            out = calc::diff_text(x, y) + " | " + std::to_string(calc::days_between(x, y));
        } else if (cmd == "A") {
            int y = std::atoi(a[0].c_str()), m = std::atoi(a[1].c_str()), d = std::atoi(a[2].c_str());
            out = calc::long_date_text(calc::make_date(y + std::atoi(a[3].c_str()), m + std::atoi(a[4].c_str()), d + std::atoi(a[5].c_str())));
        } else if (cmd == "P") {
            std::vector<std::string> t(a.begin() + 1, a.end());
            out = calc::prog_eval(t, std::atoi(a[0].c_str()));
        } else if (cmd == "R") {
            auto v = calc::prog_format(a.size() > 1 ? a[1] : "", std::atoi(a[0].c_str()));
            out = v.hex + "|" + v.dec_grouped + "|" + v.oct + "|" + v.bin + "|" + v.dec;
        } else if (cmd == "Q") out = calc::prog_parse(a.size() > 2 ? a[2] : "", std::atoi(a[0].c_str()), std::atoi(a[1].c_str()));
        else if (cmd == "N") out = calc::prog_not(a[1], std::atoi(a[0].c_str())) + " " + calc::prog_neg(a[1], std::atoi(a[0].c_str()));
        else if (cmd == "T") out = calc::prog_fits_dec(a[1], std::atoi(a[0].c_str())) ? "1" : "0";
        std::cout << out << "\n";
    }
}
