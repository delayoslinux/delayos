// 하는 일: 드라이브(USB, 카드 리더, 다른 디스크) 목록·연결·꺼내기·속성이에요 (main.py 의 drive 부분을 옮김).
//          고친 점: lsblk·udisks 는 모두 UI 스레드 밖에서 돌아요 (창이 95초 멈추던 문제), 꺼내기의 전원 끄기는
//          USB/이동식 디스크이고 다른 파티션이 연결돼 있지 않을 때만 해요 (내장 디스크가 꺼지던 문제).
//          연결·꺼내기는 UDisks2 D-Bus 로 해요 (udisksctl 출력 글자를 정규식으로 읽지 않아요).
// 부르는 곳: 화면(S2)의 Backend: DriveMonitor (driveList), mount / eject 는 작업 스레드에서, volume_info (속성 창),
//          home_drive (상태 표시줄·사이드바·홈), is_drive.
#pragma once
#include "util.h"

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace dsf::core::drives {

struct Drive {
    std::string name, path, device, text;
    bool mounted = false;
    bool removable = false;        // USB / removable disk: 꺼내기 is offered (hide it for internal disks)
    double used = 0;               // 0..1
};

// mounted disks under /run/media, /media, /mnt + unmounted USB/removable partitions (runs lsblk: blocking, ≤ 5 s)
std::vector<Drive> read_drives(const std::string &proc_mounts);
std::string unescape_mount(std::string_view s);     // /proc/mounts octal escapes (\040 \011 \012 \134)

// Watches /proc/self/mounts (POLLPRI) and /dev/disk(/by-id) (inotify) on its own thread: no wake-ups when idle,
// a 2 s poll only when the watches cannot be set. The list is read on that thread, 0.3 s after the last event.
class DriveMonitor {
public:
    using Changed = std::function<void(const std::vector<Drive> &)>;   // called on the monitor thread
    ~DriveMonitor();
    void start(Changed cb);          // reads the list once at start
    void set_exposed(bool exposed);  // hidden: only remember; shown again: read once if anything changed
    void refresh();                  // read again now, even when nothing seems to have changed (after mount / eject)
    void stop();
    std::vector<Drive> list() const;
    bool watching() const { return watching_; }   // false: the 2 s fallback poll is used
private:
    void loop();
    void poll(bool force);
    Changed cb_;
    std::thread th_;
    int wake_ = -1;
    std::atomic<bool> stop_{false}, exposed_{true}, force_{false}, stale_{false}, watching_{false};
    mutable std::mutex mu_;
    std::vector<Drive> list_;
    std::string sig_;
    bool have_sig_ = false;
};

struct MountResult { bool ok = false; std::string mount_point, error; };
MountResult mount(const std::string &dev);                          // blocking: call on a worker
struct EjectResult { bool ok = false; bool powered_off = false; std::string message, error; };
// path: a mount point of `list` or a /dev path. Blocking (up to ~65 s on a stuck device): call on a worker.
EjectResult eject(const std::string &path, const std::vector<Drive> &list);

struct Home { std::string free, total, text, pct; double used = 0; bool ok = false; };
Home home_drive();                                                   // statvfs($HOME)
bool is_drive(const std::string &path);

struct Volume {
    bool ok = false;
    std::string name, kind, fs, device, mount, model;
    int64_t used = 0, free = 0, total = 0;
    std::string used_bytes, free_bytes, total_bytes, used_text, free_text, total_text;
    double ratio = 0;
};
Volume volume_info(const std::string &path);

} // namespace dsf::core::drives
