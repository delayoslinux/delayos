// 하는 일: 아주 작은 신호/구독 도구. 예: theme::changed.connect([]{ ... });
// 부르는 곳: 모든 모듈.
#pragma once
#include <functional>
#include <vector>
namespace ds {
template <class... A> class Signal {
public:
    int connect(std::function<void(A...)> f) { s_.push_back({next_, std::move(f)}); return next_++; }
    void disconnect(int id) { for (size_t i = 0; i < s_.size(); i++) if (s_[i].first == id) { s_.erase(s_.begin() + long(i)); return; } }
    void emit(A... a) { auto copy = s_; for (auto &x : copy) x.second(a...); }
private:
    std::vector<std::pair<int, std::function<void(A...)>>> s_;
    int next_ = 1;
};
}
