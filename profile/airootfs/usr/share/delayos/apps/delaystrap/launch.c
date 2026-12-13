// 하는 일: Roblox 를 가장 빨리 켜는 작은 C 프로그램이에요(Sober 확인 → launch.conf 읽기 → flatpak 실행).
// 부르는 곳: org.delayos.delaystrap.desktop 의 Exec, roblox:// 링크, 창의 [플레이] 버튼(qml/main.qml), store/storegames.py.
//   common/delay-cache-build 가 cc 로 빌드해요. /usr/bin/delaystrap(bash)와 같은 일을 하니 둘을 함께 고치세요.
/* DelayStrap hot path: the desktop entry, roblox:// links and 플레이 start here (docs/delaystrap.md).
 *
 * Same behaviour as /usr/bin/delaystrap (the bash version, kept for the command line and as the fallback),
 * without the ~0.8 ms that starting bash costs: a few stat() calls, one small read of launch.conf, setenv,
 * prctl, execv of flatpak. Built on the installed system by delay-cache-build (pacman hook, image build):
 *     cc -O2 -s -static -o /usr/share/delayos/apps/delaystrap/launch launch.c   (dynamic if static fails)
 * and replaced by a symlink to /usr/bin/delaystrap when no compiler is there.
 *
 *   launch                     the DelayStrap window          launch --settings | --install  the window
 *   launch --play [URI]        start Roblox now               launch roblox://... | roblox-player:...
 * Keep in step with /usr/bin/delaystrap and dsback.py (launch.conf keys, preset.done, with.list).
 *
 * Besides the settings: a website's roblox-player: play link becomes a roblox://experiences/start link
 * (convert), two clicks within 2 s start Roblox once (take_lock), a link given while Sober runs closes it first
 * (flatpak kill, up to 5 s), and watch.py is started detached for the recent games and the failure notification.
 * A plain start with no link pays for none of the first three beyond one small file in $XDG_RUNTIME_DIR.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <fcntl.h>
#include <glob.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define APP "org.vinegarhq.Sober"
#define UI "/usr/bin/delay-strap"
#define BACK "/usr/share/delayos/apps/delaystrap/dsback.py"
#define WATCH "/usr/share/delayos/apps/delaystrap/watch.py"

static int exists(const char *p) { struct stat st; return stat(p, &st) == 0; }

static void ui(char **args, int n, const char *extra) {       /* exec the Python window */
    char *v[n + 5]; int k = 0;
    v[k++] = UI;
    if (extra) v[k++] = (char *)extra;
    for (int i = 0; i < n; i++) v[k++] = args[i];
    v[k] = NULL;
    execv(v[0], v);
    _exit(127);
}

static void run_wait(char *const v[]) {
    pid_t p = fork();
    if (p == 0) { execv(v[0], v); _exit(127); }
    if (p > 0) waitpid(p, NULL, 0);
}

static int read_line(const char *p, char *buf, size_t n) {   /* first line of a small file, 0 when unreadable */
    int fd = open(p, O_RDONLY | O_CLOEXEC); if (fd < 0) return 0;
    ssize_t r = read(fd, buf, n - 1); close(fd);
    if (r <= 0) return 0;
    buf[r] = 0; buf[strcspn(buf, "\n")] = 0; return 1;
}

/* Native mode of the first connected, enabled display ("2560x1440"), like delay-game: without -W/-H gamescope
 * opens a 1280x720 output and Roblox was drawn at 720p and scaled up to the screen. */
static int native_mode(char *w, char *h, size_t n) {
    glob_t g; int ok = 0; char p[512], v[64];
    if (glob("/sys/class/drm/card*-*", 0, NULL, &g) != 0) return 0;
    for (size_t i = 0; i < g.gl_pathc && !ok; i++) {
        snprintf(p, sizeof p, "%s/status", g.gl_pathv[i]);
        if (!read_line(p, v, sizeof v) || strcmp(v, "connected") != 0) continue;
        snprintf(p, sizeof p, "%s/enabled", g.gl_pathv[i]);
        if (!read_line(p, v, sizeof v) || strcmp(v, "enabled") != 0) continue;
        snprintf(p, sizeof p, "%s/modes", g.gl_pathv[i]);
        unsigned a, b;
        if (read_line(p, v, sizeof v) && sscanf(v, "%ux%u", &a, &b) == 2) {
            snprintf(w, n, "%u", a); snprintf(h, n, "%u", b); ok = 1;
        }
    }
    globfree(&g);
    return ok;
}

static int ok_value(const char *s) {                         /* [A-Za-z0-9,_-] only, like dsback.write_opts */
    for (; *s; s++) if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == ',' || *s == '-' || *s == '_')) return 0;
    return 1;
}

/* ---- website links ------------------------------------------------------------------------------------------
 * The 플레이 button of roblox.com opens
 *   roblox-player:1+launchmode:play+gameinfo:<ticket>+...+placelauncherurl:<URL-encoded https://.../PlaceLauncher.ashx?
 *       request=RequestGame|RequestGameJob|RequestPrivateGame|RequestFollowUser&placeId=..&gameId=..&accessCode=..>
 * which becomes the deep link of the Roblox app that Sober runs:
 *   roblox://experiences/start?placeId=..[&gameInstanceId=..][&accessCode=.. | &linkCode=..]   or   ?userId=..
 * plus launchData, joinAttemptId, joinAttemptOrigin and eventId when the page sent them. The text comes from a web
 * page: every value that is passed on is checked (ids are digits, the rest a short list of safe characters), anything
 * else in the link is dropped. A link that is not such a play link is not converted and goes to Sober as it came.
 * 아래 규칙은 /usr/bin/delaystrap 의 ds_convert 와 글자 하나까지 같아야 해요. */
static int hexv(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    c |= 0x20;
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static int alnum(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); }

static int ok_digits(const char *s) {                         /* ^[0-9]{1,19}$ */
    size_t l = strlen(s);
    if (l < 1 || l > 19) return 0;
    for (; *s; s++) if (*s < '0' || *s > '9') return 0;
    return 1;
}

static int ok_chars(const char *s, const char *extra, size_t max) {   /* ^[A-Za-z0-9<extra>]{1,max}$ */
    size_t l = strlen(s);
    if (l < 1 || l > max) return 0;
    for (; *s; s++) if (!alnum((unsigned char)*s) && !strchr(extra, *s)) return 0;
    return 1;
}

static void add(char *out, size_t sz, const char *key, const char *v) {
    size_t l = strlen(out);
    if (l < sz) snprintf(out + l, sz - l, "%s%s", key, v);
}

static int convert(const char *uri, char *out, size_t sz) {  /* 1 = out holds the roblox:// link */
    char buf[4096], dec[4096];
    size_t len = strlen(uri);
    if (len >= sizeof buf) return 0;
    for (size_t i = 0; i < len; i++) if (uri[i] < '!' || uri[i] > '~') return 0;
    memcpy(buf, uri, len + 1);
    const char *mode = NULL, *plu = NULL;
    char *save = NULL;
    for (char *f = strtok_r(buf, "+", &save); f; f = strtok_r(NULL, "+", &save)) {
        if (strncmp(f, "launchmode:", 11) == 0) mode = f + 11;
        else if (strncmp(f, "placelauncherurl:", 17) == 0) plu = f + 17;
    }
    if (!mode || strcmp(mode, "play") != 0 || !plu || !*plu) return 0;
    size_t d = 0;                                             /* URL-decode once; only %20..%7F may be encoded */
    for (const char *p = plu; *p; p++) {
        if (*p == '%') {
            int a = hexv((unsigned char)p[1]), b = a < 0 ? -1 : hexv((unsigned char)p[2]);
            if (a < 2 || a > 7 || b < 0) return 0;
            dec[d++] = (char)(a * 16 + b); p += 2;
        } else if (alnum((unsigned char)*p) || strchr("._~:/?&=-", *p)) dec[d++] = *p;
        else return 0;
    }
    dec[d] = 0;
    char *q = strchr(dec, '?');                               /* https://<anything>PlaceLauncher.ashx?<query> */
    if (!q || q - dec < 26 || strncasecmp(dec, "https://", 8) != 0 || strncasecmp(q - 18, "placelauncher.ashx", 18) != 0) return 0;
    const char *req = "", *place = "", *game = "", *access = "", *linkc = "", *user = "", *ldata = "", *jid = "", *jorg = "", *event = "";
    for (char *p = strtok_r(q + 1, "&", &save); p; p = strtok_r(NULL, "&", &save)) {
        char *eq = strchr(p, '='); if (!eq) continue;
        *eq = 0; const char *v = eq + 1;
#define PAR(name, dst) if (strcasecmp(p, name) == 0) { dst = v; continue; }
        PAR("request", req) PAR("placeId", place) PAR("gameId", game) PAR("accessCode", access) PAR("linkCode", linkc)
        PAR("userId", user) PAR("launchData", ldata) PAR("joinAttemptId", jid) PAR("joinAttemptOrigin", jorg) PAR("eventId", event)
#undef PAR
    }
    if (strcasecmp(req, "RequestFollowUser") == 0) {
        if (!ok_digits(user)) return 0;
        snprintf(out, sz, "roblox://experiences/start?userId=%s", user);
    } else if (strcasecmp(req, "RequestGame") == 0 || strcasecmp(req, "RequestGameJob") == 0 || strcasecmp(req, "RequestPrivateGame") == 0) {
        if (!ok_digits(place)) return 0;
        snprintf(out, sz, "roblox://experiences/start?placeId=%s", place);
        if (strcasecmp(req, "RequestGameJob") == 0) { if (ok_chars(game, "_-", 64)) add(out, sz, "&gameInstanceId=", game); }
        else if (strcasecmp(req, "RequestPrivateGame") == 0) {
            if (ok_chars(access, "_-", 64)) add(out, sz, "&accessCode=", access);
            else if (ok_chars(linkc, "_-", 64)) add(out, sz, "&linkCode=", linkc);
        }
    } else return 0;
    if (ok_chars(ldata, "%._~-", 1024)) add(out, sz, "&launchData=", ldata);
    if (ok_chars(jid, "_-", 64)) add(out, sz, "&joinAttemptId=", jid);
    if (ok_chars(jorg, "_-", 64)) add(out, sz, "&joinAttemptOrigin=", jorg);
    if (ok_chars(event, "_-", 64)) add(out, sz, "&eventId=", event);
    return 1;
}

/* A process named exactly "sober" (what `pkill -x sober` matches). Only called when a link is given. */
static int sober_running(void) {
    DIR *d = opendir("/proc"); if (!d) return 0;
    struct dirent *e; int hit = 0;
    while (!hit && (e = readdir(d))) {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        char p[300], c[16];
        snprintf(p, sizeof p, "/proc/%s/comm", e->d_name);
        int fd = open(p, O_RDONLY | O_CLOEXEC); if (fd < 0) continue;
        ssize_t r = read(fd, c, sizeof c - 1); close(fd);
        if (r > 0) { c[r] = 0; hit = strcmp(c, "sober\n") == 0; }
    }
    closedir(d);
    return hit;
}

/* One launch at a time: $XDG_RUNTIME_DIR/delaystrap-launch.lock holds the time (epoch seconds) of the last
 * launch. A second launch within 2 s of it (a double click, a page that opens the link twice), or while another
 * launcher still holds the file lock (it is closing Sober for a new link), ends without starting anything.
 * The lock is close-on-exec: it is gone the moment flatpak starts. The bash version reads and writes the same file. */
static int lock_fd = -1;

static void stamp(void) {
    char t[24];
    if (lock_fd < 0) return;
    int l = snprintf(t, sizeof t, "%ld\n", (long)time(NULL));
    if (pwrite(lock_fd, t, (size_t)l, 0) != l) return;
}

static int take_lock(void) {                                  /* 0 = do not launch */
    const char *rt = getenv("XDG_RUNTIME_DIR"); if (!rt || !*rt) return 1;
    char p[4200], t[24];
    snprintf(p, sizeof p, "%s/delaystrap-launch.lock", rt);
    lock_fd = open(p, O_RDWR | O_CREAT | O_CLOEXEC, 0600); if (lock_fd < 0) return 1;
    if (flock(lock_fd, LOCK_EX | LOCK_NB) != 0) return 0;
    ssize_t r = pread(lock_fd, t, sizeof t - 1, 0);
    if (r > 0) {
        t[r] = 0;
        long was = atol(t), now = (long)time(NULL);
        if (was > 0 && now >= was && now - was < 2) return 0;
    }
    stamp();
    return 1;
}

int main(int argc, char **argv) {
    char **args = argv + 1; int n = argc - 1;
    if (n > 0 && strcmp(args[0], "--play") == 0) { args++; n--; }
    else if (!(n > 0 && (strncmp(args[0], "roblox:", 7) == 0 || strncmp(args[0], "roblox-player:", 14) == 0)))
        ui(args, n, NULL);
    char conv[2048];                                          /* the website's play link, as the Roblox app's deep link */
    if (n > 0 && strncmp(args[0], "roblox-player:", 14) == 0 && convert(args[0], conv, sizeof conv)) args[0] = conv;

    const char *home = getenv("HOME"); if (!home) home = "/";
    char path[4200];
    const char *xd = getenv("XDG_DATA_HOME");
    if (xd && *xd) snprintf(path, sizeof path, "%s/flatpak/app/" APP "/current/active", xd);
    else snprintf(path, sizeof path, "%s/.local/share/flatpak/app/" APP "/current/active", home);
    if (!exists("/var/lib/flatpak/app/" APP "/current/active") && !exists(path)) ui(args, n, "--install");
    /* Sober is installed but has not downloaded Roblox yet (its first start): the window's guided setup
     * (onboard.py) instead of Sober's own terms and options windows. One stat() on later starts. */
    char apk[4200];
    snprintf(apk, sizeof apk, "%s/.var/app/" APP "/data/sober/packages/x86_64/com.roblox.client/base.apk", home);
    if (!exists(apk)) ui(args, n, "--setup");

    char conf[4096];
    const char *xc = getenv("XDG_CONFIG_HOME");
    if (xc && *xc) snprintf(conf, sizeof conf, "%s/delaystrap", xc); else snprintf(conf, sizeof conf, "%s/.config/delaystrap", home);

    /* once per user, after Sober wrote its config: the low-latency (or weak-PC) preset on unset keys */
    // 주의(성능): 이걸 바꾸면 느려져요 — preset.done 이 있으면 파이썬을 띄우지 않아요(파이썬 한 번이 이 프로그램 전체보다 훨씬 오래 걸림)
    snprintf(path, sizeof path, "%s/preset.done", conf);
    if (!exists(path)) {
        char cfg[4200]; snprintf(cfg, sizeof cfg, "%s/.var/app/" APP "/config/sober/config.json", home);
        if (exists(cfg)) { char *v[] = {"/usr/bin/python3", "-I", BACK, "first-run", NULL}; run_wait(v); }
    }

    /* once, after the update that removed the 모드 page (Roblox's rules of 2026-12-11): the cursor / death-sound files
     * DelayStrap had put into Sober's asset_overlay are removed (dsback.mods_cleanup; the user's own files stay).
     * One stat() when mods.json is gone, which it is after the cleanup. */
    snprintf(path, sizeof path, "%s/mods.json", conf);
    if (exists(path)) { char *v[] = {"/usr/bin/python3", "-I", BACK, "mods-cleanup", NULL}; run_wait(v); }

    /* launch.conf: key=value lines written by the window */
    char vsync[8] = "0", gamescope[8] = "0", kill[8] = "0", nvframes[8] = "1", nvthreaded[8] = "", cpus[128] = "", mem[16] = "";
    char mangohud[8] = "0", xwayland[8] = "0", hist[8] = "1", notify_join[8] = "0", notify[8] = "1";
    snprintf(path, sizeof path, "%s/launch.conf", conf);
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        char buf[2048]; ssize_t r = read(fd, buf, sizeof buf - 1); close(fd);
        if (r > 0) {
            buf[r] = 0;
            for (char *line = strtok(buf, "\n"); line; line = strtok(NULL, "\n")) {
                char *eq = strchr(line, '='); if (!eq) continue;
                *eq = 0; const char *k = line, *v = eq + 1;
                if (!ok_value(v)) continue;
#define SET(name, dst) if (strcmp(k, name) == 0) { snprintf(dst, sizeof dst, "%s", v); continue; }
                SET("vsync", vsync) SET("gamescope", gamescope) SET("kill", kill) SET("nvframes", nvframes)
                SET("nvthreaded", nvthreaded) SET("cpus", cpus) SET("mem", mem) SET("mangohud", mangohud)
                SET("xwayland", xwayland) SET("history", hist) SET("notify_join", notify_join) SET("notify", notify)
            }
        }
    }

    /* no vsync queue (Flatpak passes these into the sandbox; the Mesa of the GL extension reads them) */
    const char *pm = getenv("DELAY_PRESENT_MODE");
    if (strcmp(vsync, "1") != 0 && !(pm && strcmp(pm, "fifo") == 0)) {
        setenv("MESA_VK_WSI_PRESENT_MODE", "immediate", 0); setenv("vblank_mode", "0", 0); setenv("__GL_SYNC_TO_VBLANK", "0", 0);
    }
    if (exists("/proc/driver/nvidia/version")) {
        if (strcmp(nvframes, "app") != 0) setenv("__GL_MaxFramesAllowed", nvframes, 0);
        if (*nvthreaded) setenv("__GL_THREADED_OPTIMIZATIONS", nvthreaded, 0);
    }
    prctl(PR_SET_TIMERSLACK, 1UL, 0, 0, 0);                   /* 1 ns, inherited by flatpak, bwrap and Sober */
    const char *dry = getenv("DELAYSTRAP_DRYRUN");
    if (dry && strcmp(dry, "1") == 0) { execl("/usr/bin/true", "true", (char *)NULL); _exit(127); }
    if (dry && strcmp(dry, "cpu") == 0) {                     /* measurement: this process's CPU time so far */
        struct timespec ts; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
        printf("%ld\n", ts.tv_sec * 1000000000L + ts.tv_nsec); return 0;
    }

    if (!take_lock()) return 0;                               /* a launch is already on its way */
    /* A link while Roblox is open: Sober would keep the game it is in. Close it (flatpak kill), wait until it is
     * gone (5 s at most), then start with the link. Without a link nothing is looked up and nothing is closed. */
    int closed = 0;
    if (n > 0 && *args[0] && sober_running()) {
        char *v[] = {"/usr/bin/flatpak", "kill", APP, NULL}; run_wait(v);
        struct timespec ts = {0, 100000000L};
        for (int i = 0; i < 50 && sober_running(); i++) { nanosleep(&ts, NULL); stamp(); }
        stamp();
        closed = 1;
    }

    /* opt-in extras, each costs a process */
    if (strcmp(kill, "1") == 0 && !closed) {
        char uid[16]; snprintf(uid, sizeof uid, "%u", (unsigned)getuid());
        char *v[] = {"/usr/bin/pkill", "-u", uid, "-x", "sober", NULL}; run_wait(v);
    }
    snprintf(path, sizeof path, "%s/with.list", conf);
    FILE *w = fopen(path, "re");
    if (w) {                                                  /* 사용자 정의 연동: programs started with Roblox */
        char line[1024];
        while (fgets(line, sizeof line, w)) {
            line[strcspn(line, "\n")] = 0;
            if (!*line || *line == '#') continue;
            // fork 를 두 번 해요: 손자만 남겨서 좀비 프로세스가 안 생기고, Roblox 실행이 이 명령이 끝나길 기다리지 않아요
            if (fork() == 0) {
                setsid();
                int nul = open("/dev/null", O_RDWR);
                if (nul >= 0) { dup2(nul, 0); dup2(nul, 1); dup2(nul, 2); }
                if (fork() == 0) { execl("/bin/sh", "sh", "-c", line, (char *)NULL); _exit(127); }
                _exit(0);
            }
            wait(NULL);
        }
        fclose(w);
    }

    /* watch.py (recent games, join/leave and start-up failure notifications): detached, so the start of Roblox
     * never waits for Python; it ends by itself when Sober is gone. Not started when all three are switched off. */
    // 주의(성능): 이걸 바꾸면 느려져요 — 여기서 기다리는 건 fork 두 번뿐이에요. 파이썬이 뜨는 시간은 Roblox 실행과 겹쳐요(기다리지 않음)
    if (strcmp(hist, "1") == 0 || strcmp(notify_join, "1") == 0 || strcmp(notify, "0") != 0) {
        if (fork() == 0) {
            setsid();
            int nul = open("/dev/null", O_RDWR);
            if (nul >= 0) { dup2(nul, 0); dup2(nul, 1); dup2(nul, 2); }
            if (fork() == 0) { execl("/usr/bin/python3", "python3", "-I", WATCH, (char *)NULL); _exit(127); }
            _exit(0);
        }
        wait(NULL);
    }

    // 감싸는 순서: systemd-run(메모리 제한) → taskset(CPU) → gamescope → flatpak. bash 판(/usr/bin/delaystrap)과 같아야 해요
    char *v[n + 40]; int k = 0;
    char memprop[64], gw[16], gh[16];
    if (*mem) {
        snprintf(memprop, sizeof memprop, "MemoryMax=%sG", mem);
        v[k++] = "/usr/bin/systemd-run"; v[k++] = "--user"; v[k++] = "--scope"; v[k++] = "--quiet"; v[k++] = "--collect";
        v[k++] = "-p"; v[k++] = memprop; v[k++] = "--";
    }
    if (*cpus) { v[k++] = "/usr/bin/taskset"; v[k++] = "-c"; v[k++] = cpus; }
    if (strcmp(gamescope, "1") == 0 && !getenv("GAMESCOPE_WAYLAND_DISPLAY") && exists("/usr/bin/gamescope")) {
        v[k++] = "/usr/bin/gamescope"; v[k++] = "-f"; v[k++] = "--immediate-flips"; v[k++] = "--force-grab-cursor";
        if (native_mode(gw, gh, sizeof gw)) { v[k++] = "-W"; v[k++] = gw; v[k++] = "-H"; v[k++] = gh; }
        v[k++] = "--";
    }
    v[k++] = "/usr/bin/flatpak"; v[k++] = "run";
    /* MangoHud: the Flatpak extension's Vulkan layer draws when MANGOHUD=1 is set inside the sandbox (the page only
     * offers the switch when the extension is installed); the user's own ~/.config/MangoHud is readable there */
    if (strcmp(mangohud, "1") == 0) { v[k++] = "--env=MANGOHUD=1"; v[k++] = "--filesystem=xdg-config/MangoHud:ro"; }
    if (strcmp(xwayland, "1") == 0) { v[k++] = "--nosocket=wayland"; v[k++] = "--socket=x11"; }   /* XWayland로 실행 */
    v[k++] = APP;
    for (int i = 0; i < n; i++) v[k++] = args[i];
    v[k] = NULL;
    execv(v[0], v);
    perror("delaystrap: exec");
    return 127;
}
