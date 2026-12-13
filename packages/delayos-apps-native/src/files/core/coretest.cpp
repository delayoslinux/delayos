// 하는 일: 파일 탐색기 C++ 뒷단의 시험 도구예요. 함수 하나를 불러 결과를 JSON 한 줄로 찍어요.
//          tests/files_core_cmp.py 가 같은 일을 파이썬판(fileops.py, transfer.py, main.py)으로 해서 둘을 비교해요.
// 부르는 곳: 개발자, VM 시험 (설치하지 않아요).
//   delay-files-core-test <명령> [인자…]      명령 목록: delay-files-core-test help
#include "apps.h"
#include "archives.h"
#include "drives.h"
#include "fileops.h"
#include "info.h"
#include "mime.h"
#include "ops.h"
#include "thumbs.h"
#include "transfer.h"
#include "util.h"

#include <algorithm>
#include <cstdio>
#include <unistd.h>
#include <cstring>
#include <iostream>
#include <string>

using namespace dsf::core;

namespace {
Json strs(const std::vector<std::string> &v) { Json a = Json::arr(); for (auto &s : v) a.push(Json(s)); return a; }
Json res_json(const OpResult &r) {
    Json o = Json::obj();
    o.set("select", r.select).set("error", r.error).set("message", r.message).set("cardTitle", r.card_title).set("cardText", r.card_text)
        .set("moved", r.moved).set("cancelled", r.cancelled);
    return o;
}
Json drive_json(const drives::Drive &d) {
    Json o = Json::obj();
    o.set("name", d.name).set("path", d.path).set("device", d.device).set("mounted", d.mounted).set("used", d.used).set("text", d.text)
        .set("removable", d.removable);
    return o;
}
Choice parse_choice(const std::string &s) {
    return s == "skip" ? Choice::Skip : s == "keep" ? Choice::Keep : s == "cancel" ? Choice::Cancel : Choice::Overwrite;
}
void out(const Json &j) { std::cout << j.dump() << "\n"; }

// ops script: one op per line on stdin, results one JSON line each (same Ops instance: undo works across lines)
//   trash P…  | delete P… | restore P… | empty | zip DST P… | extract P | undo | rename P NAME | new DIR folder|file
//   copy DST ANSWER[:all] P… | move DST ANSWER[:all] P…      (ANSWER: overwrite skip keep cancel)
int ops_script() {
    Ops ops;
    std::string line;
    while (std::getline(std::cin, line)) {
        auto f = split(line, '\t');
        if (f.empty() || f[0].empty()) continue;
        std::string c = f[0];
        std::vector<std::string> a(f.begin() + 1, f.end());
        OpResult r;
        if (c == "rename") {
            std::string err;
            std::string p = ops.rename(a.at(0), a.at(1), err);
            Json o = Json::obj(); o.set("path", p).set("error", err); out(o); continue;
        }
        if (c == "new") {
            std::string err;
            std::string p = ops.new_item(a.at(0), a.at(1) == "folder", err);
            Json o = Json::obj(); o.set("path", p).set("error", err); out(o); continue;
        }
        if (c == "trash") r = ops.trash(a);
        else if (c == "trashin") { std::string open = a.at(0); r = ops.trash(std::vector<std::string>(a.begin() + 1, a.end()), open); }
        else if (c == "delete") r = ops.delete_forever(a);
        else if (c == "restore") r = ops.restore(a);
        else if (c == "empty") r = ops.empty_trash();
        else if (c == "zip") r = ops.compress(std::vector<std::string>(a.begin() + 1, a.end()), a.at(0));
        else if (c == "extract") r = ops.extract(a.at(0));
        else if (c == "undo") r = ops.undo();
        else if (c == "copy" || c == "move") {
            auto ans = split(a.at(1), ':');
            Choice ch = parse_choice(ans[0]);
            bool all = ans.size() > 1;
            Json asked = Json::arr();
            auto job = ops.make_job(std::vector<std::string>(a.begin() + 2, a.end()), a.at(0), c == "copy",
                                    [&](const Conflict &k) {
                                        auto t = Ops::conflict_text(k, c == "copy");
                                        Json q = Json::obj();
                                        q.set("name", t.name).set("where", t.where).set("isDir", t.is_dir).set("more", t.more);
                                        asked.push(q);
                                        return std::pair{ch, all};
                                    }, nullptr);
            if (!job) { out(Json::obj().set("refused", true)); continue; }
            r = ops.run_job(*job);
            Json o = res_json(r);
            Json undo = Json::arr();
            for (auto &u : job->done) {
                Json x = Json::arr();
                x.push(Json(u.kind == Undo::Copy ? "copy" : u.kind == Undo::Move ? "move" : "replaced"));
                x.push(Json(u.a));
                if (u.kind != Undo::Copy) x.push(Json(u.b));
                undo.push(x);
            }
            o.set("done", undo).set("asked", asked).set("skipped", job->skipped).set("total", job->total).set("byBytes", job->by_bytes)
                .set("exact", job->exact);
            out(o);
            continue;
        } else { out(Json::obj().set("unknown", c)); continue; }
        out(res_json(r));
    }
    return 0;
}
} // namespace

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s <command> [args]  (help)\n", argv[0]); return 2; }
    std::string c = argv[1];
    std::vector<std::string> a(argv + 2, argv + argc);
    auto arg = [&](size_t i) -> const std::string & { static const std::string e; return i < a.size() ? a[i] : e; };
    if (c == "help") {
        puts("unique_name DIR NAME | copy_name DIR NAME | trash_items | dir_size P | human_size N | human_time TS [long]\n"
             "pyfmt FMT ARGS… | display_name P | crumbs P | drives | volume P | home_drive | is_drive P | mount DEV | eject P\n"
             "mime_file P | mime_name NAME | parents TYPE | comment TYPE | kind P | icon P | info P [hidden] | open_with P\n"
             "expand_exec EXEC PATHS… | thumb P [big] | thumb_name P [big] | extractable NAME | ops (stdin script) | monitor SECONDS");
        return 0;
    }
    if (c == "unique_name") { out(Json(fileops::unique_name(arg(0), arg(1)))); return 0; }
    if (c == "copy_name") { out(Json(fileops::copy_name(arg(0), arg(1)))); return 0; }
    if (c == "trash_items") {
        Json l = Json::arr();
        auto items = fileops::trash_items();
        std::sort(items.begin(), items.end(), [](auto &x, auto &y) { return x.tname < y.tname; });
        for (auto &t : items) { Json o = Json::obj(); o.set("tname", t.tname).set("path", t.path).set("orig", t.orig).set("date", t.date); l.push(o); }
        out(l); return 0;
    }
    if (c == "dir_size") {
        auto d = fileops::dir_size(arg(0), a.size() > 1 ? atoll(arg(1).c_str()) : 200000);
        Json o = Json::arr(); o.push(Json(d.bytes)); o.push(Json(d.files)); o.push(Json(d.more)); o.push(Json(fileops::dir_size_text(d)));
        out(o); return 0;
    }
    if (c == "human_size") { out(Json(human_size(atoll(arg(0).c_str())))); return 0; }
    if (c == "human_time") { out(Json(human_time(atof(arg(0).c_str()), arg(1) == "long"))); return 0; }
    if (c == "pyfmt") {
        std::vector<Arg> v;
        for (size_t i = 1; i < a.size(); i++) {
            const std::string &s = a[i];
            if (!s.empty() && strspn(s.c_str(), "-0123456789") == s.size()) v.emplace_back((long long)atoll(s.c_str()));
            else if (!s.empty() && strspn(s.c_str(), "-0123456789.") == s.size()) v.emplace_back(atof(s.c_str()));
            else v.emplace_back(s);
        }
        out(Json(pyfmt(arg(0), v))); return 0;
    }
    if (c == "display_name") { out(Json(display_name(arg(0)))); return 0; }
    if (c == "crumbs") {
        Json l = Json::arr();
        for (auto &x : info::crumbs(arg(0))) { Json o = Json::obj(); o.set("name", x.name).set("path", x.path); l.push(o); }
        out(l); return 0;
    }
    if (c == "drives") {
        std::string m;
        read_file("/proc/mounts", m);
        Json l = Json::arr();
        for (auto &d : drives::read_drives(m)) l.push(drive_json(d));
        out(l); return 0;
    }
    if (c == "volume") {
        auto v = drives::volume_info(arg(0));
        Json o = Json::obj();
        if (v.ok)
            o.set("name", v.name).set("kind", v.kind).set("fs", v.fs).set("used", v.used).set("free", v.free).set("total", v.total)
                .set("usedBytes", v.used_bytes).set("freeBytes", v.free_bytes).set("totalBytes", v.total_bytes).set("usedText", v.used_text)
                .set("freeText", v.free_text).set("totalText", v.total_text).set("ratio", v.ratio).set("device", v.device)
                .set("mount", v.mount).set("model", v.model);
        out(o); return 0;
    }
    if (c == "home_drive") {
        auto h = drives::home_drive();
        Json o = Json::obj();
        o.set("free", h.free).set("total", h.total).set("used", h.used);
        if (h.ok) o.set("text", h.text).set("pct", h.pct);
        out(o); return 0;
    }
    if (c == "is_drive") { out(Json(drives::is_drive(arg(0)))); return 0; }
    if (c == "mount") { auto r = drives::mount(arg(0)); out(Json::obj().set("ok", r.ok).set("mount", r.mount_point).set("error", r.error)); return 0; }
    if (c == "eject") {
        std::string m; read_file("/proc/mounts", m);
        auto r = drives::eject(arg(0), drives::read_drives(m));
        out(Json::obj().set("ok", r.ok).set("poweredOff", r.powered_off).set("message", r.message).set("error", r.error));
        return 0;
    }
    if (c == "monitor") {           // prints the list at start and at every change, for N seconds
        drives::DriveMonitor mon;
        mon.start([](const std::vector<drives::Drive> &l) {
            Json j = Json::arr(); for (auto &d : l) j.push(drive_json(d)); out(j); fflush(stdout);
        });
        sleep((unsigned)atoi(arg(0).c_str()));
        std::cout << "watching " << (mon.watching() ? "yes" : "no") << "\n";
        mon.stop();
        return 0;
    }
    if (c == "mime_file") { out(Json(mime::for_file(arg(0)))); return 0; }
    if (c == "mime_name") { out(Json(mime::for_name(arg(0)))); return 0; }
    if (c == "parents") { out(strs(mime::parents(arg(0)))); return 0; }
    if (c == "comment") { out(Json(mime::comment(arg(0)))); return 0; }
    if (c == "kind") { out(Json(mime::kind_of(arg(0), is_dir(arg(0))))); return 0; }
    if (c == "icon") { out(Json(mime::icon_of(arg(0), is_dir(arg(0))))); return 0; }
    if (c == "info") {
        auto d = info::info(arg(0), arg(1) == "hidden");
        Json o = Json::obj();
        if (d.ok) {
            o.set("name", d.name).set("path", d.path).set("isDir", d.is_dir).set("kind", d.kind).set("icon", d.icon).set("modified", d.modified)
                .set("created", d.created).set("opened", d.opened).set("where", d.where).set("size", d.size).set("bytes", d.bytes)
                .set("modifiedLong", d.modified_long).set("isImage", d.is_image).set("isText", d.is_text).set("preview", d.preview);
            if (d.is_dir) o.set("contains", d.contains);
        }
        out(o); return 0;
    }
    if (c == "open_with") {
        Json l = Json::arr();
        for (auto &x : apps::open_with(arg(0))) { Json o = Json::obj(); o.set("id", x.id).set("name", x.name).set("icon", x.icon); l.push(o); }
        out(l); return 0;
    }
    if (c == "expand_exec") {
        Json l = Json::arr();
        for (auto &r : apps::expand_exec(arg(0), std::vector<std::string>(a.begin() + 1, a.end()), "ICON", "NAME", "/x.desktop")) l.push(strs(r));
        out(l); return 0;
    }
    if (c == "thumb") { out(Json(thumbs::make(arg(0), arg(1) == "big"))); return 0; }
    if (c == "thumb_name") { out(Json(thumbs::cache_path(arg(0), arg(1) == "big"))); return 0; }
    if (c == "extractable") { out(Json(archive::extractable(arg(0)))); return 0; }
    if (c == "ops") return ops_script();
    fprintf(stderr, "unknown command %s\n", c.c_str());
    return 2;
}
