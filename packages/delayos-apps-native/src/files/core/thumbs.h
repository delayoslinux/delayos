// 하는 일: 그림 파일의 미리보기(썸네일)예요. freedesktop 캐시(~/.cache/thumbnails/{normal,large})를 KDE·GNOME 과
//          같이 써요. PNG·JPEG·WebP 는 이 프로세스의 작업 스레드(최대 4개, 최근 요청 먼저)가 직접 줄이고, 다른 형식
//          (GIF, SVG, BMP, TIFF, ICO, AVIF, HEIC, JXL …)은 필요할 때만 뜨는 작은 Qt 도우미(delay-files-thumbq)가
//          파이썬판과 같은 QImageReader 로 만들어요. 고친 점: Thumb::MTime 이 없는 캐시는 다시 만들고, 파일은 0600.
// 부르는 곳: 화면(S2)의 FileIcon / 세부 정보 창. url() 은 UI 스레드에서 자주 불러도 돼요 (기억해 둔 답만 돌려줌).
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <list>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>

namespace dsf::core::thumbs {

struct Thumb {
    std::string file;      // local file to show ("" = being made / none). May be the picture itself (no cache).
    uint32_t gen = 0;      // bumped when the same file was made again (an image cache keyed on the path must reload)
};

// one picture: the cached thumbnail path (made now if needed), the picture itself when it cannot be cached, "".
// Blocking; any thread. big: 256 px (large), else 128 px (normal).
std::string make(const std::string &path, bool big);
// the freedesktop names, for tests
std::string cache_dir();
std::string cache_path(const std::string &path, bool big);

class Thumbs {
public:
    // changed: called on a worker thread when a new result is in (coalesce: the Python app bumped rev after 40 ms)
    explicit Thumbs(std::function<void()> changed);
    ~Thumbs();
    Thumb url(const std::string &path, bool big);       // UI thread
    void started();                                      // the first frame is up: workers may begin (≤ 2 s gate)
    size_t size() const;
private:
    struct Hit { Thumb t; double checked = 0; };
    void work();
    std::function<void()> changed_;
    mutable std::mutex mu_;
    std::condition_variable cv_;
    std::deque<std::pair<std::string, bool>> queue_;
    std::set<std::pair<std::string, bool>> pending_;
    std::map<std::pair<std::string, bool>, Hit> ready_;
    std::list<std::pair<std::string, bool>> order_;      // insertion order, for the 20 000 cap
    int threads_ = 0, max_threads_ = 2;
    uint32_t gen_ = 0;
    bool stop_ = false, gate_ = false;
    double born_ = 0;
};

} // namespace dsf::core::thumbs
