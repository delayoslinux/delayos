// 하는 일: module.h 구현 (등록 순서대로 불러요).
#include "core/module.h"
#include <utility>
#include <vector>

namespace ds::init {
static std::vector<std::pair<int, void (*)()>> &regs() { static std::vector<std::pair<int, void (*)()>> r; return r; }
Reg::Reg(int phase, void (*fn)()) { regs().push_back({phase, fn}); }
void run(int phase) {
    for (auto &r : regs()) if (r.first == phase) r.second();
}
}
