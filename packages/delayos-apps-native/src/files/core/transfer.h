// 하는 일: 복사·이동 작업 한 건(Job)이에요 (transfer.py 를 옮김): 진행률, 취소, 같은 이름이 있을 때 묻기,
//          실행 취소용 기록. 작업 스레드에서 run() 을 불러요. 화면과는 ask / progress 두 콜백으로만 이어져요.
// 부르는 곳: core/ops.cpp (Ops::transfer), core/dnd.cpp (drop_mode 의 same_device / inside).
#pragma once
#include "util.h"

#include <atomic>
#include <functional>
#include <string>
#include <vector>

namespace dsf::core {

bool same_device(const std::string &src, const std::string &dstdir);   // lstat(src).st_dev == stat(dstdir).st_dev
bool inside(const std::string &child, const std::string &parent);      // child is parent or below it

struct Undo {                      // one record of job.done (undone in reverse)
    enum Kind { Copy, Move, Replaced } kind;
    std::string a, b;              // Copy: dst | Move: src, dst | Replaced: dst, tname
};

struct Conflict {
    std::string name, src, dst, dir;
    bool is_dir = false;           // both real folders (merge)
    int more = 0;                  // conflicts left after this one
    struct Side { int64_t size = 0; double mtime = 0; bool is_dir = false; } src_st, dst_st;
};
enum class Choice { Overwrite, Skip, Keep, Cancel };

class Job {
public:
    // ask: blocks the worker until the user answers (the UI may poll `cancel`); progress: at most every 0.08 s.
    using Ask = std::function<std::pair<Choice, bool>(const Conflict &)>;
    using Progress = std::function<void(const Job &)>;
    Job(std::vector<std::string> paths, std::string dstdir, bool copy, Ask ask, Progress progress);

    // Returns the last path created (to select it). err.cancelled on cancel; done stays valid either way.
    std::string run(Error &err);

    std::vector<std::string> paths;
    std::string dstdir;
    bool copy;
    std::atomic<bool> cancel{false};
    std::vector<Undo> done;
    // progress state (read by the progress callback on the worker thread)
    int64_t total = 0, pos = 0;
    bool exact = true, by_bytes = true;
    std::string current;
    int count = 0, skipped = 0, conflicts_left = 0;
    double started = 0;             // CLOCK_MONOTONIC seconds

private:
    bool check(Error &err);
    void tick(int64_t n, const std::string *name = nullptr, bool force = false);
    bool scan(Error &err);
    bool resolve(const std::string &src, const std::string &dst, Choice &out, Error &err);
    bool copy_file(const std::string &src, const std::string &dst, Error &err);
    bool copy_tree(const std::string &src, const std::string &dst, Error &err);
    bool place(const std::string &src, const std::string &dst, Error &err);
    bool discard(const std::string &dst, Error &err);
    bool merge(const std::string &src, const std::string &dst, Error &err);
    std::string transfer(const std::string &src, const std::string &dstdir, Error &err);

    Ask ask_;
    Progress progress_;
    bool has_policy_ = false;
    Choice policy_ = Choice::Overwrite;
    double last_ = 0;
};

double mono_now();

} // namespace dsf::core
