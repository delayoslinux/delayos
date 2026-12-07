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
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <glob.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define APP "org.vinegarhq.Sober"
#define UI "/usr/bin/delay-strap"
#define BACK "/usr/share/delayos/apps/delaystrap/dsback.py"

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

int main(int argc, char **argv) {
    char **args = argv + 1; int n = argc - 1;
    if (n > 0 && strcmp(args[0], "--play") == 0) { args++; n--; }
    else if (!(n > 0 && (strncmp(args[0], "roblox:", 7) == 0 || strncmp(args[0], "roblox-player:", 14) == 0)))
        ui(args, n, NULL);

    const char *home = getenv("HOME"); if (!home) home = "/";
    char path[4200];
    const char *xd = getenv("XDG_DATA_HOME");
    if (xd && *xd) snprintf(path, sizeof path, "%s/flatpak/app/" APP "/current/active", xd);
    else snprintf(path, sizeof path, "%s/.local/share/flatpak/app/" APP "/current/active", home);
    if (!exists("/var/lib/flatpak/app/" APP "/current/active") && !exists(path)) ui(args, n, "--install");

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

    /* launch.conf: key=value lines written by the window */
    char vsync[8] = "0", gamescope[8] = "0", kill[8] = "0", nvframes[8] = "1", nvthreaded[8] = "", cpus[128] = "", mem[16] = "";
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
                SET("nvthreaded", nvthreaded) SET("cpus", cpus) SET("mem", mem)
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

    /* opt-in extras, each costs a process */
    if (strcmp(kill, "1") == 0) {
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

    // 감싸는 순서: systemd-run(메모리 제한) → taskset(CPU) → gamescope → flatpak. bash 판(/usr/bin/delaystrap)과 같아야 해요
    char *v[n + 28]; int k = 0;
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
    v[k++] = "/usr/bin/flatpak"; v[k++] = "run"; v[k++] = APP;
    for (int i = 0; i < n; i++) v[k++] = args[i];
    v[k] = NULL;
    execv(v[0], v);
    perror("delaystrap: exec");
    return 127;
}
