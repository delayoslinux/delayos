// 하는 일: 게임 컨트롤의 입력 부분. 키보드·마우스를 Android 게임의 터치로 바꿔요 (가상 터치스크린).
// 부르는 곳: delay-gamecontrols(gcinput.py)가 pkexec로 켜요 (org.delayos.gamecontrols.policy, 비밀번호 없음).
//   빌드: tools/content-pkgs.sh가 /usr/lib/delayos/delay-gamecontrols-input으로 컴파일해요.
//
// Game controls input (Android games under Waydroid). Root, started by the overlay through pkexec; its whole
// life is the overlay's stdin pipe: EOF (overlay closed or crashed) -> every grab is released, every touch is
// lifted and the virtual devices go away (the kernel drops grabs of a closed fd anyway).
//
// While the game window is active ("active 1") the keyboards are grabbed (EVIOCGRAB): keys of the layout become
// touches on a virtual touchscreen; every other key goes on unchanged through a virtual keyboard, so shortcuts
// (Alt+Tab, Win+G, F12) keep working. Mice are grabbed only while the mouse is captured (aim): their motion
// drags the aim (or a held swipe) touch, mapped buttons and wheel become taps. Alt turns the capture off and on
// (and still reaches the desktop). Nothing typed is ever written to stdout: it only says "ready" / "capture N".
//
// stdin, one command per line (coordinates in logical screen px, as the overlay draws the chips):
//   screen W H                      size of the screen the touches are on (creates the touchscreen, says "touch eventN")
//   clear                           forget the layout (lifts every touch)
//   tap|repeat|swipe CODE X Y       one key (evdev code; 0x1000 wheel up, 0x1001 wheel down)
//   stick UP LEFT DOWN RIGHT X Y R  joystick
//   aim X Y R                       mouse aim ring
//   speed F                         px of finger travel per mouse count (aim, swipe)
//   capture 0|1                     mouse captured at start (layout with aim)
//   active 0|1                      the game window is (not) the active window
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#define NAME_PREFIX "DelayOS game controls"
#define MAXDEV 48
#define MAXCTL 64
#define SLOTS 10
#define WHEEL_UP 0x1000
#define WHEEL_DOWN 0x1001
#define BITS(n) (((n) + 8 * sizeof(long) - 1) / (8 * sizeof(long)))
#define TEST(b, n) (((b)[(n) / (8 * sizeof(long))] >> ((n) % (8 * sizeof(long)))) & 1)

enum { T_TAP, T_REPEAT, T_SWIPE, T_STICK, T_AIM };
struct ctl {
    int type, code[4], x, y, r, slot;
    int held;           // tap/repeat/swipe: key down; stick: bit per direction
    int phase;          // repeat: 1 = finger down
    long long due;      // repeat/stick/wheel tap/aim idle timer (ms, 0 = none)
    double ax, ay;      // aim / swipe finger position
};
struct dev { int fd, kbd, mouse, grabbed, want; unsigned char down[KEY_CNT / 8 + 1]; char node[32]; };

static struct ctl ctl[MAXCTL];
static double speed = 1.0;
static int nctl, sw = 0, sh = 0, tfd = -1, kfd = -1, active = 0, capture = 0, can_capture = 0;
static struct dev devs[MAXDEV];
static int ndev;
static int slot_on[SLOTS], slot_id[SLOTS], touches, next_id = 1, cur_slot = -1;
static unsigned char fwd_down[KEY_CNT / 8 + 1];

static long long now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
static void ev(int fd, int type, int code, int val) {
    struct input_event e;
    memset(&e, 0, sizeof e);
    e.type = type; e.code = code; e.value = val;
    if (fd >= 0 && write(fd, &e, sizeof e) < 0) { /* device gone: nothing to do */ }
}
static void syn(int fd) { ev(fd, EV_SYN, SYN_REPORT, 0); }
static int clampi(double v, int hi) { return v < 0 ? 0 : v > hi - 1 ? hi - 1 : (int)v; }

// ---- virtual touchscreen ----------------------------------------------------------------------------------
static void touch_at(int s, double x, double y) {
    if (tfd < 0 || s < 0) return;
    if (cur_slot != s) { ev(tfd, EV_ABS, ABS_MT_SLOT, s); cur_slot = s; }
    if (!slot_on[s]) {
        slot_on[s] = 1; slot_id[s] = next_id++ & 0xffff;
        ev(tfd, EV_ABS, ABS_MT_TRACKING_ID, slot_id[s]);
        if (touches++ == 0) ev(tfd, EV_KEY, BTN_TOUCH, 1);
    }
    ev(tfd, EV_ABS, ABS_MT_POSITION_X, clampi(x, sw));
    ev(tfd, EV_ABS, ABS_MT_POSITION_Y, clampi(y, sh));
    ev(tfd, EV_ABS, ABS_X, clampi(x, sw));
    ev(tfd, EV_ABS, ABS_Y, clampi(y, sh));
    syn(tfd);
}
static void touch_up(int s) {
    if (tfd < 0 || s < 0 || !slot_on[s]) return;
    if (cur_slot != s) { ev(tfd, EV_ABS, ABS_MT_SLOT, s); cur_slot = s; }
    ev(tfd, EV_ABS, ABS_MT_TRACKING_ID, -1);
    slot_on[s] = 0;
    if (--touches == 0) ev(tfd, EV_KEY, BTN_TOUCH, 0);
    syn(tfd);
}
static void lift_all(void) {
    for (int i = 0; i < nctl; i++) { ctl[i].held = 0; ctl[i].phase = 0; ctl[i].due = 0; }
    for (int s = 0; s < SLOTS; s++) touch_up(s);
}
static int setup_abs(int fd, int code, int max) {
    struct uinput_abs_setup a;
    memset(&a, 0, sizeof a);
    a.code = code; a.absinfo.maximum = max;
    return ioctl(fd, UI_ABS_SETUP, &a);
}
static int make_touch(int w, int h) {
    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return -1;
    ioctl(fd, UI_SET_EVBIT, EV_KEY); ioctl(fd, UI_SET_KEYBIT, BTN_TOUCH);
    ioctl(fd, UI_SET_EVBIT, EV_ABS);
    int codes[] = { ABS_X, ABS_Y, ABS_MT_SLOT, ABS_MT_TRACKING_ID, ABS_MT_POSITION_X, ABS_MT_POSITION_Y };
    for (int i = 0; i < 6; i++) ioctl(fd, UI_SET_ABSBIT, codes[i]);
    ioctl(fd, UI_SET_PROPBIT, INPUT_PROP_DIRECT);
    setup_abs(fd, ABS_X, w - 1); setup_abs(fd, ABS_Y, h - 1);
    setup_abs(fd, ABS_MT_POSITION_X, w - 1); setup_abs(fd, ABS_MT_POSITION_Y, h - 1);
    setup_abs(fd, ABS_MT_SLOT, SLOTS - 1); setup_abs(fd, ABS_MT_TRACKING_ID, 0xffff);
    struct uinput_setup u;
    memset(&u, 0, sizeof u);
    u.id.bustype = BUS_VIRTUAL; u.id.vendor = 0xde1a; u.id.product = 1;
    snprintf(u.name, sizeof u.name, NAME_PREFIX " touch");
    if (ioctl(fd, UI_DEV_SETUP, &u) < 0 || ioctl(fd, UI_DEV_CREATE) < 0) { close(fd); return -1; }
    return fd;
}
// "touch eventN": the overlay asks KWin to map this touchscreen to the screen it covers
static void report_touch(void) {
    char sys[64] = "", p[160];
    if (tfd < 0 || ioctl(tfd, UI_GET_SYSNAME(sizeof sys), sys) < 0) return;
    snprintf(p, sizeof p, "/sys/devices/virtual/input/%s", sys);
    DIR *d = opendir(p);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) if (!strncmp(e->d_name, "event", 5)) { printf("touch %s\n", e->d_name); fflush(stdout); break; }
    closedir(d);
}
// keyboard + mouse that carries on every event this program does not use
static int make_kbd(void) {
    int fd = open("/dev/uinput", O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return -1;
    ioctl(fd, UI_SET_EVBIT, EV_KEY); ioctl(fd, UI_SET_EVBIT, EV_REL); ioctl(fd, UI_SET_EVBIT, EV_LED);
    for (int k = 1; k < BTN_MISC; k++) ioctl(fd, UI_SET_KEYBIT, k);
    for (int k = BTN_MOUSE; k <= BTN_TASK; k++) ioctl(fd, UI_SET_KEYBIT, k);
    for (int k = KEY_OK; k < BTN_DPAD_UP; k++) ioctl(fd, UI_SET_KEYBIT, k);
    int rels[] = { REL_X, REL_Y, REL_HWHEEL, REL_WHEEL, REL_WHEEL_HI_RES, REL_HWHEEL_HI_RES };
    for (int i = 0; i < 6; i++) ioctl(fd, UI_SET_RELBIT, rels[i]);
    for (int l = 0; l <= LED_MISC; l++) ioctl(fd, UI_SET_LEDBIT, l);
    struct uinput_setup u;
    memset(&u, 0, sizeof u);
    u.id.bustype = BUS_VIRTUAL; u.id.vendor = 0xde1a; u.id.product = 2;
    snprintf(u.name, sizeof u.name, NAME_PREFIX " keyboard");
    if (ioctl(fd, UI_DEV_SETUP, &u) < 0 || ioctl(fd, UI_DEV_CREATE) < 0) { close(fd); return -1; }
    return fd;
}

// ---- real devices -------------------------------------------------------------------------------------------
static void dev_open(const char *name) {
    if (strncmp(name, "event", 5) || ndev >= MAXDEV) return;
    for (int i = 0; i < ndev; i++) if (!strcmp(devs[i].node, name)) return;
    char p[64];
    snprintf(p, sizeof p, "/dev/input/%s", name);
    int fd = open(p, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return;
    char nm[256] = "";
    unsigned long kb[BITS(KEY_CNT)] = {0}, rb[BITS(REL_CNT)] = {0};
    ioctl(fd, EVIOCGNAME(sizeof nm), nm);
    ioctl(fd, EVIOCGBIT(EV_KEY, sizeof kb), kb);
    ioctl(fd, EVIOCGBIT(EV_REL, sizeof rb), rb);
    int kbd = TEST(kb, KEY_A) && TEST(kb, KEY_SPACE);
    int mouse = TEST(rb, REL_X) && TEST(rb, REL_Y) && TEST(kb, BTN_LEFT);
    if (!strncmp(nm, NAME_PREFIX, strlen(NAME_PREFIX)) || (!kbd && !mouse)) { close(fd); return; }
    struct dev *d = &devs[ndev++];
    memset(d, 0, sizeof *d);
    d->fd = fd; d->kbd = kbd; d->mouse = mouse;
    snprintf(d->node, sizeof d->node, "%s", name);
}
static void dev_close(int i) {
    close(devs[i].fd);
    devs[i] = devs[--ndev];
}
static void scan(void) {
    DIR *dir = opendir("/dev/input");
    if (!dir) return;
    struct dirent *e;
    while ((e = readdir(dir))) dev_open(e->d_name);
    closedir(dir);
}

// ---- controls -----------------------------------------------------------------------------------------------
static int alloc_slot(void) {
    for (int s = 0; s < SLOTS; s++) {
        int used = 0;
        for (int i = 0; i < nctl; i++) if (ctl[i].slot == s) used = 1;
        if (!used) return s;
    }
    return -1;
}
static struct ctl *aim_ctl(void) { for (int i = 0; i < nctl; i++) if (ctl[i].type == T_AIM) return &ctl[i]; return NULL; }
static struct ctl *held_swipe(void) { for (int i = 0; i < nctl; i++) if (ctl[i].type == T_SWIPE && ctl[i].held) return &ctl[i]; return NULL; }

static void stick_apply(struct ctl *c) {
    double dx = ((c->held >> 3) & 1) - ((c->held >> 1) & 1), dy = ((c->held >> 2) & 1) - (c->held & 1);
    if (!c->held || (dx == 0 && dy == 0)) { touch_up(c->slot); c->due = 0; return; }
    double n = sqrt(dx * dx + dy * dy);
    if (!slot_on[c->slot]) {              // put the thumb down in the middle first: Android sticks start there
        touch_at(c->slot, c->x, c->y);
        c->due = now_ms() + 16;
        return;
    }
    if (c->due) return;                   // the move follows when the timer fires
    touch_at(c->slot, c->x + dx / n * c->r * 0.9, c->y + dy / n * c->r * 0.9);
}

// a key or button of the layout went down/up; 1 = used here
static int map_key(int code, int val) {
    int used = 0;
    for (int i = 0; i < nctl; i++) {
        struct ctl *c = &ctl[i];
        if (c->type == T_STICK) {
            for (int d = 0; d < 4; d++) if (c->code[d] == code) {
                used = 1;
                if (val == 2) continue;
                c->held = val ? c->held | (1 << d) : c->held & ~(1 << d);
                stick_apply(c);
            }
            continue;
        }
        if (c->type == T_AIM || c->code[0] != code) continue;
        used = 1;
        if (val == 2 || (val ? 1 : 0) == c->held) continue;
        c->held = val ? 1 : 0;
        if (c->type == T_REPEAT) {
            if (val) { touch_at(c->slot, c->x, c->y); c->phase = 1; c->due = now_ms() + 40; }
            else { touch_up(c->slot); c->phase = 0; c->due = 0; }
        } else if (val) {
            c->ax = c->x; c->ay = c->y;
            touch_at(c->slot, c->x, c->y);
            if (code == WHEEL_UP || code == WHEEL_DOWN) c->due = now_ms() + 50;
        } else touch_up(c->slot);
    }
    return used;
}
static void aim_move(int dx, int dy) {
    struct ctl *c = held_swipe();
    if (c) { c->ax += dx * speed; c->ay += dy * speed; touch_at(c->slot, c->ax, c->ay); return; }
    c = aim_ctl();
    if (!c) return;
    if (!slot_on[c->slot]) { c->ax = c->x; c->ay = c->y; touch_at(c->slot, c->ax, c->ay); }
    c->ax += dx * speed; c->ay += dy * speed;
    if (hypot(c->ax - c->x, c->ay - c->y) > c->r) {   // the finger reached the edge of the ring: start again in the middle
        touch_up(c->slot);
        c->ax = c->x + dx * speed; c->ay = c->y + dy * speed;
        touch_at(c->slot, c->x, c->y);
    }
    touch_at(c->slot, c->ax, c->ay);
    c->due = now_ms() + 400;                          // lifted when the mouse rests
}

// ---- grabs --------------------------------------------------------------------------------------------------
static int any_down(int fd) {
    unsigned long kb[BITS(KEY_CNT)] = {0};
    if (ioctl(fd, EVIOCGKEY(sizeof kb), kb) < 0) return 0;
    for (size_t i = 0; i < BITS(KEY_CNT); i++) if (kb[i]) return 1;
    return 0;
}
static void release_dev(struct dev *d) {
    // what this device had pressed through us: lift it before the desktop sees the device again
    for (int k = 0; k < KEY_CNT; k++) if (d->down[k / 8] & (1 << (k % 8))) {
        if (!map_key(k, 0) && (fwd_down[k / 8] & (1 << (k % 8)))) { ev(kfd, EV_KEY, k, 0); fwd_down[k / 8] &= ~(1 << (k % 8)); }
    }
    memset(d->down, 0, sizeof d->down);
    syn(kfd);
}
// 1 = a grab is still waiting for keys to be let go
static int regrab(void) {
    int waiting = 0;
    for (int i = 0; i < ndev; i++) {
        struct dev *d = &devs[i];
        d->want = (d->kbd && active && nctl) || (d->mouse && active && capture);
        if (d->want && !d->grabbed) {
            if (any_down(d->fd)) { waiting = 1; continue; }   // a key the desktop saw go down must come up there
            if (ioctl(d->fd, EVIOCGRAB, 1) == 0) d->grabbed = 1;
        } else if (!d->want && d->grabbed) {
            release_dev(d);
            ioctl(d->fd, EVIOCGRAB, 0);
            d->grabbed = 0;
        }
    }
    return waiting;
}
static void set_capture(int on) {
    on = on && can_capture;
    if (on == capture) return;
    capture = on;
    if (!on) {
        struct ctl *a = aim_ctl();
        if (a) { touch_up(a->slot); a->due = 0; }
    }
    printf("capture %d\n", capture);
    fflush(stdout);
}

static void on_event(struct dev *d, struct input_event *e) {
    if (e->type == EV_SYN) { syn(kfd); return; }
    if (e->type == EV_KEY) {
        int k = e->code, mouse_btn = k >= BTN_MOUSE && k <= BTN_TASK;
        if (e->value == 0 && (fwd_down[k / 8] & (1 << (k % 8)))) {      // went down on the desktop: comes up there
            d->down[k / 8] &= ~(1 << (k % 8)); fwd_down[k / 8] &= ~(1 << (k % 8));
            ev(kfd, EV_KEY, k, 0);
            return;
        }
        if (e->value == 1) d->down[k / 8] |= 1 << (k % 8);
        else if (e->value == 0) d->down[k / 8] &= ~(1 << (k % 8));
        if (k == KEY_LEFTALT && e->value == 1 && active) set_capture(!capture);
        if (!(mouse_btn && !capture) && map_key(k, e->value)) return;
        if (mouse_btn && capture) return;                    // a captured mouse clicks nothing on the desktop
        if (e->value == 1) fwd_down[k / 8] |= 1 << (k % 8);
        else if (e->value == 0) fwd_down[k / 8] &= ~(1 << (k % 8));
        ev(kfd, EV_KEY, k, e->value);
        return;
    }
    if (e->type == EV_REL) {
        if (capture && d->mouse) {
            if (e->code == REL_X) aim_move(e->value, 0);
            else if (e->code == REL_Y) aim_move(0, e->value);
            else if (e->code == REL_WHEEL && e->value) { map_key(e->value > 0 ? WHEEL_UP : WHEEL_DOWN, 1); }
            return;
        }
        ev(kfd, EV_REL, e->code, e->value);
    }
}

// ---- commands -----------------------------------------------------------------------------------------------
static void command(char *l) {
    struct ctl c;
    memset(&c, 0, sizeof c);
    int a, b, w, h;
    double sp;
    char t[16];
    if (sscanf(l, "screen %d %d", &w, &h) == 2 && w > 0 && h > 0 && w < 32768 && h < 32768) {
        if (w != sw || h != sh || tfd < 0) {
            lift_all();
            if (tfd >= 0) close(tfd);
            sw = w; sh = h; cur_slot = -1; touches = 0;
            tfd = make_touch(w, h);
            report_touch();
        }
    } else if (!strncmp(l, "clear", 5)) {
        lift_all(); nctl = 0; can_capture = 0; set_capture(0);
    } else if (sscanf(l, "%15s %i %d %d", t, &a, &c.x, &c.y) == 4 && nctl < MAXCTL &&
               (!strcmp(t, "tap") || !strcmp(t, "repeat") || !strcmp(t, "swipe"))) {
        c.type = !strcmp(t, "tap") ? T_TAP : !strcmp(t, "repeat") ? T_REPEAT : T_SWIPE;
        c.code[0] = a; c.slot = alloc_slot();
        if (c.slot < 0) return;
        if (c.type == T_SWIPE || (a >= BTN_MOUSE && a <= BTN_TASK) || a == WHEEL_UP || a == WHEEL_DOWN) can_capture = 1;
        ctl[nctl++] = c;
    } else if (sscanf(l, "stick %i %i %i %i %d %d %d", &c.code[0], &c.code[1], &c.code[2], &c.code[3], &c.x, &c.y, &c.r) == 7 && nctl < MAXCTL) {
        c.type = T_STICK; c.slot = alloc_slot();
        if (c.slot >= 0) ctl[nctl++] = c;
    } else if (sscanf(l, "aim %d %d %d", &c.x, &c.y, &c.r) == 3 && nctl < MAXCTL) {
        c.type = T_AIM; c.slot = alloc_slot();
        if (c.slot >= 0) { ctl[nctl++] = c; can_capture = 1; }
    } else if (sscanf(l, "speed %lf", &sp) == 1 && sp > 0 && sp < 20) {
        speed = sp;
    } else if (sscanf(l, "capture %d", &b) == 1) {
        set_capture(b);
    } else if (sscanf(l, "active %d", &b) == 1) {
        if (!b) lift_all();
        active = b ? 1 : 0;
    }
}

static volatile sig_atomic_t quit;
static void on_sig(int s) { (void)s; quit = 1; }

int main(void) {
    signal(SIGTERM, on_sig); signal(SIGINT, on_sig); signal(SIGHUP, on_sig); signal(SIGPIPE, SIG_IGN);
    kfd = make_kbd();
    if (kfd < 0) { printf("error uinput\n"); fflush(stdout); return 1; }
    int ino = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (ino >= 0) inotify_add_watch(ino, "/dev/input", IN_CREATE);     // (not IN_ATTRIB: reading a device changes its times)
    scan();
    fcntl(0, F_SETFL, fcntl(0, F_GETFL) | O_NONBLOCK);
    printf("ready\n");
    fflush(stdout);
    char buf[4096];
    size_t have = 0;
    int waiting = 0;
    while (!quit) {
        struct pollfd p[MAXDEV + 3];
        int n = 0;
        p[n++] = (struct pollfd){ .fd = 0, .events = POLLIN };
        p[n++] = (struct pollfd){ .fd = ino, .events = POLLIN };
        p[n++] = (struct pollfd){ .fd = kfd, .events = POLLIN };
        int base = n;
        for (int i = 0; i < ndev; i++) p[n++] = (struct pollfd){ .fd = devs[i].fd, .events = POLLIN };
        long long t = now_ms(), next = -1;
        for (int i = 0; i < nctl; i++) if (ctl[i].due && (next < 0 || ctl[i].due < next)) next = ctl[i].due;
        int timeout = waiting ? 20 : next < 0 ? -1 : next <= t ? 0 : (int)(next - t);
        if (poll(p, n, timeout) < 0 && errno != EINTR) break;
        if (p[0].revents & (POLLIN | POLLHUP | POLLERR)) {
            ssize_t r = read(0, buf + have, sizeof buf - 1 - have);
            if (r == 0 || (r < 0 && errno != EAGAIN && errno != EINTR)) break;      // the overlay is gone
            if (r > 0) {
                have += r; buf[have] = 0;
                char *s = buf, *nl;
                while ((nl = strchr(s, '\n'))) { *nl = 0; command(s); s = nl + 1; }
                have = strlen(s); memmove(buf, s, have + 1);
                if (have >= sizeof buf - 1) have = 0;
            }
        }
        if (ino >= 0 && (p[1].revents & POLLIN)) {
            char ib[4096];
            while (read(ino, ib, sizeof ib) > 0) {}
            scan();                                           // (root: a new node opens at once, no wait for udev)
        }
        if (p[2].revents & POLLIN) {                          // LEDs (Caps Lock...) the desktop sets: to the real keyboards
            struct input_event e;
            while (read(kfd, &e, sizeof e) == sizeof e)
                if (e.type == EV_LED)
                    for (int i = 0; i < ndev; i++) if (devs[i].kbd && devs[i].grabbed) { ev(devs[i].fd, EV_LED, e.code, e.value); syn(devs[i].fd); }
        }
        for (int i = ndev - 1; i >= 0; i--) {
            if (!(p[base + i].revents & (POLLIN | POLLERR | POLLHUP))) continue;
            struct input_event e[64];
            ssize_t r;
            while ((r = read(devs[i].fd, e, sizeof e)) > 0)
                if (devs[i].grabbed) for (size_t j = 0; j < r / sizeof *e; j++) on_event(&devs[i], &e[j]);
            if (r < 0 && errno == ENODEV) dev_close(i);
        }
        t = now_ms();
        for (int i = 0; i < nctl; i++) {
            struct ctl *c = &ctl[i];
            if (!c->due || c->due > t) continue;
            c->due = 0;
            if (c->type == T_REPEAT && c->held) {
                if (c->phase) { touch_up(c->slot); c->phase = 0; c->due = t + 60; }
                else { touch_at(c->slot, c->x, c->y); c->phase = 1; c->due = t + 40; }
            } else if (c->type == T_STICK) stick_apply(c);
            else if (c->type == T_AIM) touch_up(c->slot);
            else if (c->code[0] == WHEEL_UP || c->code[0] == WHEEL_DOWN) { touch_up(c->slot); c->held = 0; }
        }
        waiting = regrab();
    }
    active = 0; nctl = 0;
    lift_all();
    for (int i = 0; i < ndev; i++) if (devs[i].grabbed) { release_dev(&devs[i]); ioctl(devs[i].fd, EVIOCGRAB, 0); }
    if (tfd >= 0) { ioctl(tfd, UI_DEV_DESTROY); close(tfd); }
    ioctl(kfd, UI_DEV_DESTROY);
    close(kfd);
    return 0;
}
