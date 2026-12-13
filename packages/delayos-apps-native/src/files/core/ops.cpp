// 하는 일: ops.h 의 구현이에요 (main.py 의 작업 슬롯과 같은 메시지·같은 실행 취소 기록).
// 부르는 곳: 화면(S2)의 Backend.
#include "ops.h"
#include "archives.h"
#include "fileops.h"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace dsf::core {

namespace {
const char *Q1 = "\xe2\x80\x9c", *Q2 = "\xe2\x80\x9d";      // “ ”
bool virtual_path(const std::string &p) { return starts(p, "home:") || starts(p, "trash") || starts(p, "search:"); }
}

bool Ops::try_begin() { bool f = false; return busy_.compare_exchange_strong(f, true); }
void Ops::end() { busy_ = false; }
std::string Ops::busy_text() { return tr("다른 작업이 진행 중이에요"); }

void Ops::push(Rec r) { std::lock_guard<std::mutex> g(mu_); undo_.push_back(std::move(r)); }
bool Ops::can_undo() const { std::lock_guard<std::mutex> g(mu_); return !undo_.empty(); }

std::string Ops::rename(const std::string &path, const std::string &newname0, std::string &error) {
    std::string newname = strip(newname0);
    if (starts(path, fileops::trash_files() + "/")) return "";        // items in the trash keep their names
    if (newname.empty() || newname.find('/') != std::string::npos || newname == basename(path)) return "";
    std::string dst = join(dirname(path), newname);
    if (lexists(dst)) { error = pyfmt(tr("“%s” 이름이 이미 있어요"), {newname}); return ""; }
    if (::rename(path.c_str(), dst.c_str()) != 0) { error = errtext(errno); return ""; }
    Rec r; r.k = Rec::Rename;
    r.a = path; r.b = dst;
    push(std::move(r));
    return dst;
}

std::string Ops::new_item(const std::string &dir, bool folder, std::string &error) {
    if (virtual_path(dir)) return "";
    std::string p = join(dir, fileops::unique_name(dir, folder ? tr("새 폴더") : tr("새 텍스트 문서.txt")));
    if (folder) {
        if (mkdir(p.c_str(), 0777) != 0) { error = errtext(errno); return ""; }
    } else {
        int fd = open(p.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
        if (fd < 0) { error = errtext(errno); return ""; }
        close(fd);
    }
    Rec r; r.k = Rec::New;
    r.a = p;
    push(std::move(r));
    return p;
}

OpResult Ops::trash(std::vector<std::string> paths, const std::string &open_folder) {
    OpResult res;
    std::vector<std::string> keep;
    for (auto &p : paths) {
        if (p.empty() || starts(p, fileops::trash_files())) continue;
        // the folder being shown is never trashed through a fallback (details pane with nothing selected)
        if (!open_folder.empty() && rstrip_slash(p) == rstrip_slash(open_folder)) continue;
        keep.push_back(p);
    }
    if (keep.empty()) return res;
    Rec r; r.k = Rec::Trash;
    Error err;
    for (auto &p : keep) {
        std::string t = fileops::trash(p, err);
        if (t.empty()) break;
        r.trash.emplace_back(p, t);
    }
    if (!r.trash.empty()) push(std::move(r));       // what did reach the trash can still be undone
    if (err) { res.error = err.msg; return res; }
    res.message = keep.size() == 1 ? pyfmt(tr("“%s”을(를) 휴지통으로 옮겼어요"), {basename(keep[0])})
                                   : pyfmt(tr("항목 %d개를 휴지통으로 옮겼어요"), {(int)keep.size()});
    return res;
}

OpResult Ops::delete_forever(const std::vector<std::string> &paths) {
    OpResult res;
    for (auto &p : paths) {
        Error err;
        if (!fileops::delete_forever(p, err)) { res.error = err.msg; return res; }
    }
    res.message = tr("영구 삭제했어요");
    return res;
}

OpResult Ops::restore(const std::vector<std::string> &paths) {
    OpResult res;
    for (auto &p : paths) {
        Error err;
        if (fileops::restore(basename(p), err).empty()) { res.error = err.msg; return res; }
    }
    res.message = tr("원래 위치로 되돌렸어요");
    return res;
}

OpResult Ops::empty_trash() {
    fileops::empty_trash();
    OpResult res;
    res.message = tr("휴지통을 비웠어요");
    return res;
}

OpResult Ops::compress(const std::vector<std::string> &paths, const std::string &dstdir) {
    OpResult res;
    Error err;
    std::string out = archive::zip_paths(paths, dstdir, err);
    if (out.empty()) { res.error = err.msg; return res; }
    Rec r; r.k = Rec::New;
    r.a = out;
    push(std::move(r));
    res.select = out;
    res.message = tr("ZIP 파일을 만들었어요");
    return res;
}

OpResult Ops::extract(const std::string &path) {
    OpResult res;
    Error err;
    std::string sel = archive::extract_here(path, err);
    if (sel.empty()) { res.error = err.msg; return res; }
    res.select = err ? std::string() : sel;
    res.message = tr("압축을 풀었어요");
    return res;
}

OpResult Ops::undo() {
    OpResult res;
    Rec op;
    {
        std::lock_guard<std::mutex> g(mu_);
        if (undo_.empty()) return res;
        op = std::move(undo_.back());
        undo_.pop_back();
    }
    std::string title = tr("실행 취소함");
    switch (op.k) {
    case Rec::Trash: {
        std::string last;
        for (auto it = op.trash.rbegin(); it != op.trash.rend(); ++it) {
            Error err;
            last = fileops::restore(it->second, err);
            if (err) { res.error = err.msg; return res; }
        }
        res.card_title = title;
        res.card_text = op.trash.size() == 1 ? pyfmt(tr("“%s”을(를) 휴지통에서 되돌렸어요"), {basename(op.trash[0].first)})
                                             : pyfmt(tr("항목 %d개를 휴지통에서 되돌렸어요"), {(int)op.trash.size()});
        res.select = last;
        return res;
    }
    case Rec::Rename: {
        if (lexists(op.a)) {
            std::string n = basename(op.a);
            push(std::move(op));         // kept: the user can rename the other file and try again
            res.error = pyfmt(tr("“%s”(이)라는 이름이 이미 있어요"), {n});
            return res;
        }
        if (::rename(op.b.c_str(), op.a.c_str()) != 0) { res.error = errtext(errno); return res; }
        res.card_title = title;
        res.card_text = pyfmt(tr("이름을 “%s”(으)로 되돌렸어요"), {basename(op.a)});
        res.select = op.a;
        return res;
    }
    case Rec::New: {
        Error err;
        if (fileops::trash(op.a, err).empty()) { res.error = err.msg; return res; }
        res.card_title = title;
        res.card_text = pyfmt(tr("“%s”을(를) 휴지통으로 옮겼어요"), {basename(op.a)});
        return res;
    }
    case Rec::Transfer: {
        int n = 0;
        std::string last;
        for (auto it = op.transfer.rbegin(); it != op.transfer.rend(); ++it) {
            Error err;
            if (it->kind == Undo::Copy) {
                if (lexists(it->a) && !fileops::trash(it->a, err).empty()) n++;
            } else if (it->kind == Undo::Move) {
                if (lexists(it->b) && !lexists(it->a)) {
                    makedirs(dirname(it->a));
                    if (fileops::move(it->b, it->a, err)) { last = it->a; n++; }
                }
            } else {
                fileops::restore(it->b, err);        // the overwritten item comes back from the trash
            }
        }
        res.card_title = title;
        res.card_text = pyfmt(tr("항목 %d개를 되돌렸어요"), {n});
        res.select = last;
        return res;
    }
    }
    return res;
}

std::unique_ptr<Job> Ops::make_job(std::vector<std::string> paths, const std::string &dstdir, bool copy, Job::Ask ask,
                                   Job::Progress progress) {
    std::vector<std::string> keep;
    for (auto &p : paths) if (!p.empty()) keep.push_back(p);
    if (keep.empty() || virtual_path(dstdir)) return nullptr;
    return std::make_unique<Job>(std::move(keep), dstdir, copy, std::move(ask), std::move(progress));
}

OpResult Ops::run_job(Job &job) {
    OpResult res;
    Error err;
    std::string sel = job.run(err);
    if (!job.done.empty()) {
        Rec r; r.k = Rec::Transfer;
        r.transfer = job.done;
        push(std::move(r));
    }
    int n = 0;
    for (auto &d : job.done) if (d.kind != Undo::Replaced) n++;
    res.moved = n;
    res.select = err ? std::string() : sel;
    if (err.cancelled) {
        res.cancelled = true;
        res.message = tr("작업을 취소했어요");
    } else if (err) {
        res.error = err.shown();
    } else if (n) {
        std::string what = job.paths.size() == 1 ? std::string(Q1) + basename(rstrip_slash(job.paths[0])) + Q2
                                                 : pyfmt(tr("항목 %d개"), {(int)job.paths.size() - job.skipped});
        res.message = pyfmt(job.copy ? tr("%s을(를) “%s”에 복사했어요") : tr("%s을(를) “%s”에 옮겼어요"), {what, display_name(job.dstdir)});
        if (job.skipped) res.message += pyfmt(tr(" (%d개 건너뜀)"), {job.skipped});
    }
    return res;
}

JobCard Ops::job_card(const Job &j) {
    JobCard c;
    if (mono_now() - j.started < 0.45) return c;       // quick jobs never flash a progress card
    std::string title = j.copy ? tr("항목 %d개 복사 중") : tr("항목 %d개 이동 중");
    double frac;
    std::string amount;
    if (j.by_bytes) {
        frac = (j.exact && j.total > 0) ? (double)j.pos / j.total : -1.0;
        amount = j.exact ? human_size(j.pos) + " / " + human_size(j.total) : human_size(j.pos);
    } else {
        frac = j.total ? (double)j.pos / j.total : -1.0;
        amount = std::to_string(j.pos) + " / " + std::to_string(j.total);
    }
    c.active = true;
    c.title = pyfmt(title, {j.count});
    c.detail = j.current.empty() ? amount : std::string(Q1) + j.current + Q2 + "  \xc2\xb7  " + amount;
    c.fraction = frac < 1.0 ? frac : 1.0;
    c.to = display_name(j.dstdir);
    return c;
}

ConflictText Ops::conflict_text(const Conflict &c, bool copy) {
    auto side = [](const Conflict::Side &s) {
        return (s.is_dir ? tr("폴더") : human_size(s.size)) + "  \xc2\xb7  " + human_time(s.mtime);
    };
    ConflictText t;
    t.name = c.name;
    t.where = display_name(c.dir);
    t.is_dir = c.is_dir;
    t.src_text = side(c.src_st);
    t.dst_text = side(c.dst_st);
    t.more = c.more;
    t.copy = copy;
    return t;
}

} // namespace dsf::core
