// 하는 일: 작업 관리자의 자료 쪽이에요. /proc 을 한 번 훑어 프로세스 목록과 전체 사용률을 만들고(Sampler),
//          성능 페이지 항목(CPU·메모리·디스크·네트워크·GPU·배터리·센서)을 만들어요(Perf). 화면은 main.cpp 가 그려요.
// 부르는 곳: taskmanager/main.cpp. 파이썬 판 apps/taskmanager/main.py, hwinfo.py, sensors.py 를 옮긴 것이에요.
//          Sampler::sweep 과 Perf::build 는 작업 스레드에서 한 번에 하나씩만 돌아요 (창 스레드는 묶고·정렬하고·그려요).
#pragma once
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace tmgr {

struct Proc {
    int pid = 0, ppid = 0, threads = 0, nice = 0;
    std::string name, user, cmd, status;
    double cpu = 0, mem = 0, disk = 0, cputime = 0;
};
struct Totals { double cpu = 0, mem = 0, disk = 0, net = 0; };

// one sweep over /proc; keeps the previous counters to compute rates (worker thread)
class Sampler {
public:
    std::vector<Proc> sweep(Totals &tot);
    std::unordered_map<int, double> pnet;                       // pid -> network bytes/s (ss)
    std::map<std::string, uint64_t> mem;                        // /proc/meminfo of the last sweep (bytes)
    struct Disk { uint64_t rd = 0, wr = 0, busy = 0, nio = 0, ms = 0; };
    std::map<std::string, Disk> disks;                          // /proc/diskstats
    std::map<std::string, std::pair<uint64_t, uint64_t>> nets;  // interface -> (sent, received)
    std::map<std::string, std::pair<bool, int>> nic;            // interface -> (running, speed Mbit/s)
private:
    struct Static { std::string start, name, user, cmd; bool mine = false; int seen = 0; };
    struct Raw { std::string stat; int ppid = 0, threads = 0, nice = 0; double cpu_t = 0, mem = 0; std::string status; uint64_t io = 0; bool settled = false; };
    std::unordered_map<int, std::pair<double, uint64_t>> prev_;   // pid -> (cpu time, io bytes)
    std::unordered_map<int, Static> static_;
    std::unordered_map<int, uint64_t> kthreads_;                // pid -> inode of /proc/<pid>
    std::unordered_map<int, Raw> raw_;
    std::unordered_map<unsigned, std::string> users_;
    double prev_t_ = -1;
    long long prev_busy_ = -1, prev_total_ = -1;
    long long prev_disk_ = -1, prev_net_ = -1;
    std::set<std::string> whole_, disk_names_;
    std::vector<std::string> nic_key_;
    double nic_t_ = 0;
    std::map<std::pair<std::string, std::string>, std::pair<int, uint64_t>> socks_;
    bool socks_valid_ = false;
    std::string user_of(unsigned uid);
    void totals(double now, double dt, Totals &tot);
    void net_sweep(double dt);
};

bool is_disk(const std::string &n);
std::string fmt_mem(double b);
std::string fmt_bps(double bits);
std::string fmt_rate(double bps);
std::string fmt(const char *f, ...) __attribute__((format(printf, 1, 2)));

// a 성능 page item (one entry of the side list and its detail)
struct PerfItem {
    std::string key, title, icon, value, sub, model;
    std::vector<float> hist;                        // 60 values, NaN = before the first sample
    float max = 100;                                // 0 = automatic scale
    std::vector<std::vector<std::string>> kv;       // [label, value] or [label, value, "note"]
    std::vector<std::pair<std::string, std::string>> info;
    std::vector<float> thist;                       // temperature line (empty: none)
    std::string temp, tlevel;
    struct SRow { std::string h, l, c, mn, mx, lv; };
    std::vector<SRow> rows;                         // 센서 table
    std::string empty;
};

class Perf {
public:
    Perf();
    ~Perf();
    // full=false: only push cpu / mem into the histories (page not shown) and stop nvidia-smi
    std::vector<PerfItem> build(const Sampler &s, const std::vector<Proc> &procs, const Totals &t, bool full);
    bool built = false;
    void stop_nvsmi();
private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

// 시작 앱
struct StartRow { std::string id, name, icon, publisher, impact, kind; bool enabled = true; };
std::vector<StartRow> startup_apps(const std::vector<Proc> &procs);
bool set_startup_enabled(const std::string &sid, bool on, std::function<void(bool ok)> unit_done);

// 서비스
struct SvcRow { std::string name, unit, desc, state; bool running = false; };
bool list_services(std::vector<SvcRow> &out);
void service_action(const std::string &unit, const std::string &action);

// actions
std::string starttime(int pid);
void ioprio_idle(int pid);
bool run_task(const std::string &cmd);
} // namespace tmgr
