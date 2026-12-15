// Sleep on the VM's existing uevent socket without retaining a Python heap.
// exec keeps the PID, socket queue and in-memory display state intact.
#define _GNU_SOURCE
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static int is_hotplug(const char *data, size_t len) {
    int drm = 0, hotplug = 0;
    while (len) {
        size_t n = strnlen(data, len);
        if (n == len) break;
        drm |= !strcmp(data, "SUBSYSTEM=drm");
        hotplug |= !strcmp(data, "HOTPLUG=1");
        len -= n + 1;
        data += n + 1;
    }
    return drm && hotplug;
}

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    char *end;
    long fd = strtol(argv[1], &end, 10);
    if (*end || fd < 3 || fd > INT_MAX) return 2;
    for (;;) {
        char data[8192];
        ssize_t n = recv((int)fd, data, sizeof(data), 0);
        if (n < 0 && (errno == EINTR || errno == ENOBUFS)) continue;
        if (n <= 0) return 1;
        if (!is_hotplug(data, (size_t)n)) continue;

        struct timespec now;
        if (clock_gettime(CLOCK_MONOTONIC, &now)) return 1;
        char stamp[48];
        snprintf(stamp, sizeof(stamp), "%lld.%09ld", (long long)now.tv_sec, now.tv_nsec);
        execl("/usr/lib/delayos/delay-vm-autofit", "delay-vm-autofit",
              "--hotplug", argv[1], argv[2], stamp, (char *)NULL);
        perror("delay-vm-autofit");
        return 1;
    }
}
