// One-shot client for delay-shell. Serialize concurrent shortcuts under the
// same well-known name as the Python client, including its final bus barrier.
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <systemd/sd-bus.h>
#include <time.h>

#define SHELL_BUS "org.delayos.Shell"
#define BUS "org.freedesktop.DBus"
#define BUS_PATH "/org/freedesktop/DBus"
#define TIMEOUT_US (5ULL * 1000000)

static uint64_t now_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}

static int acquire(sd_bus *bus) {
    int r = sd_bus_request_name(bus, SHELL_BUS,
                                SD_BUS_NAME_ALLOW_REPLACEMENT | SD_BUS_NAME_QUEUE);
    if (r != 0) return r;

    // NameAcquired is unicast, so an explicit match rule is unnecessary.
    const uint64_t deadline = now_us() + TIMEOUT_US;
    for (;;) {
        uint64_t now = now_us();
        if (now >= deadline) return -ETIMEDOUT;
        sd_bus_message *msg = NULL;
        r = sd_bus_process(bus, &msg);
        if (r < 0) return r;
        if (!r) {
            r = sd_bus_wait(bus, deadline - now);
            if (r < 0) return r;
            continue;
        }
        if (!msg) continue;
        const char *name = NULL;
        int owned = sd_bus_message_is_signal(msg, BUS, "NameAcquired")
            && sd_bus_message_get_sender(msg)
            && !strcmp(sd_bus_message_get_sender(msg), BUS)
            && sd_bus_message_read(msg, "s", &name) > 0
            && !strcmp(name, SHELL_BUS);
        sd_bus_message_unref(msg);
        if (owned) return 1;
    }
}

static int send_popup(sd_bus *bus, const char *member, const char *popup, const char *query) {
    int r = sd_bus_set_method_call_timeout(bus, TIMEOUT_US);
    if (r < 0) return r;
    r = acquire(bus);
    if (r < 0) return r;
    // Meta+N selects the notifications pane before opening Control Center.
    // Route both signals under one name so a second shortcut can't interleave.
    if (!strcmp(popup, "notifications")) {
        popup = "controlcenter";
        r = sd_bus_emit_signal(bus, "/org/delayos/Shell", SHELL_BUS, "Query",
                               "ss", popup, "notifications");
        if (r < 0) return r;
    }
    r = sd_bus_emit_signal(bus, "/org/delayos/Shell", SHELL_BUS, member,
                           query ? "ss" : "s", popup, query);
    if (r < 0) return r;
    // Keep the name until the bus has routed the signal to its subscribers.
    return sd_bus_call_method(bus, BUS, BUS_PATH, BUS, "GetId", NULL, NULL, "");
}

int main(int argc, char **argv) {
    static const char *const popups[] = {
        "start", "commandbar", "controlcenter", "calendar", "clipboard", "emoji",
        "perfmode", "start-allapps", "winx", "allapps", "all", NULL
    };
    const char *member = NULL;
    if (argc == 3) {
        if (!strcmp(argv[1], "toggle")) member = "Toggle";
        if (!strcmp(argv[1], "show")) member = "Show";
        if (!strcmp(argv[1], "hide")) member = "Hide";
    } else if (argc == 4 && !strcmp(argv[1], "query")) member = "Query";
    int valid = member && !strcmp(member, "Toggle") && !strcmp(argv[2], "notifications");
    for (int i = 0; member && popups[i]; ++i)
        if (!strcmp(argv[2], popups[i])) valid = 1;
    if (!valid) {
        fputs("usage: delay-shell toggle|show|hide <start|commandbar|controlcenter|calendar|clipboard|emoji|perfmode|start-allapps|winx|allapps|all>\n", stderr);
        return 2;
    }
    sd_bus *bus = NULL;
    int r = sd_bus_open_user(&bus);
    if (r >= 0) r = send_popup(bus, member, argv[2], argc == 4 ? argv[3] : NULL);
    else {
        fputs("delay-shell: no session bus\n", stderr);
        return 1;
    }
    sd_bus_flush_close_unref(bus);
    if (r < 0) fprintf(stderr, "delay-shell: %s\n", strerror(-r));
    return r < 0;
}
