// 하는 일: 모니터(출력) 꽂기/빼기를 따라가며 모니터마다 표면 하나씩(바탕 화면 배경 등)을 만들고 없애요.
//          주 모니터(바탕 화면 아이콘이 놓이는 곳)도 골라요: KScreen 의 우선 출력, 없으면 맨 왼쪽 위, 없으면 첫 번째.
// 부르는 곳: desktop (배경·아이콘), 모니터별로 무언가 띄우는 다른 모듈.
#pragma once
#include <functional>
#include <memory>
#include <vector>
#include "core/signal.h"
#include "wl/wl.h"

namespace ds::monitor {
// the screen that shows the desktop icons; nullptr while no output exists
Output *primary();
// emitted after an output was added or removed (primary() may have changed)
extern Signal<> changed;

// One T per output, created on hotplug and destroyed on unplug. T(Output*) must exist.
template <class T> class PerOutput {
public:
    PerOutput() {
        auto &wl = Wl::get();
        for (auto *o : wl.outputs) if (o->done) add(o);
        wl.on_output_added.push_back([this](Output *o) { add(o); });
        wl.on_output_removed.push_back([this](Output *o) {
            for (size_t i = 0; i < v_.size(); i++) if (v_[i].first == o) { v_.erase(v_.begin() + long(i)); break; }
        });
    }
    template <class F> void each(F f) { for (auto &x : v_) f(*x.second); }
    T *on(Output *o) { for (auto &x : v_) if (x.first == o) return x.second.get(); return nullptr; }
private:
    void add(Output *o) { for (auto &x : v_) if (x.first == o) return; v_.push_back({o, std::make_unique<T>(o)}); }
    std::vector<std::pair<Output *, std::unique_ptr<T>>> v_;
};
}
