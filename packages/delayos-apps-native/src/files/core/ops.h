// 하는 일: 파일 탐색기 Backend 의 "작업" 부분이에요 (main.py 의 _run / transfer / trash / undo 를 화면 없이 옮김):
//          새로 만들기, 이름 바꾸기, 휴지통, 영구 삭제, 되돌리기, 휴지통 비우기, 압축, 압축 풀기, 복사·이동, 실행 취소,
//          그리고 그 결과 글자(알림, 카드, 진행 카드, 같은 이름 대화 상자의 글자).
// 부르는 곳: 화면(S2)의 Backend. 사용법:
//   UI 스레드: if (!ops.try_begin()) { error(ops.busy_text()); return; }  →  작업 스레드: OpResult r = ops.trash(...);
//   →  UI 스레드: ops.end(); r 를 보여 줌 (error / card / message), 다시 읽기, r.select 고르기.
//   rename / new_item 은 파이썬처럼 UI 스레드에서 바로 불러도 돼요 (빠른 시스템 호출 하나).
#pragma once
#include "transfer.h"
#include "util.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace dsf::core {

struct OpResult {
    std::string select;            // path to select after the reload ("" none)
    std::string error;             // shown as an error toast (wins over the rest)
    std::string message;           // pill toast
    std::string card_title, card_text;   // card toast (undo)
    int moved = 0;                 // transfer: items copied/moved (paste after cut: clear the clipboard only when > 0)
    bool cancelled = false;
};

// the job card (main.py _job_tick): active is false for the first 0.45 s
struct JobCard { bool active = false; std::string title, detail, to; double fraction = 0; };
// the conflict dialog payload (main.py _ask_conflict)
struct ConflictText { std::string name, where, src_text, dst_text; bool is_dir = false, copy = true; int more = 0; };

class Ops {
public:
    // one background op at a time ("다른 작업이 진행 중이에요")
    bool try_begin();
    void end();
    bool busy() const { return busy_.load(); }
    static std::string busy_text();

    // synchronous (as in Python): "" + error on failure, "" + no error when refused silently
    std::string rename(const std::string &path, const std::string &newname, std::string &error);
    std::string new_item(const std::string &dir, bool folder, std::string &error);

    // background ops (call between try_begin and end, on a worker thread)
    // open_folder: the folder shown; it is never trashed through a fallback path (details pane with nothing selected)
    OpResult trash(std::vector<std::string> paths, const std::string &open_folder = {});
    OpResult delete_forever(const std::vector<std::string> &paths);
    OpResult restore(const std::vector<std::string> &paths);
    OpResult empty_trash();
    OpResult compress(const std::vector<std::string> &paths, const std::string &dstdir);
    OpResult extract(const std::string &path);
    OpResult undo();
    bool can_undo() const;

    // copy / move: make_job on the UI thread (nullptr: refused, maybe with error), run_job on the worker
    std::unique_ptr<Job> make_job(std::vector<std::string> paths, const std::string &dstdir, bool copy,
                                  Job::Ask ask, Job::Progress progress);
    OpResult run_job(Job &job);
    static JobCard job_card(const Job &job);
    static ConflictText conflict_text(const Conflict &c, bool copy);

private:
    struct Rec {
        enum K { Trash, Rename, New, Transfer } k = Trash;
        std::vector<std::pair<std::string, std::string>> trash;   // (orig, tname)
        std::string a, b;                                         // Rename old/new, New path
        std::vector<Undo> transfer;
    };
    void push(Rec r);
    std::atomic<bool> busy_{false};
    mutable std::mutex mu_;
    std::vector<Rec> undo_;
};

} // namespace dsf::core
