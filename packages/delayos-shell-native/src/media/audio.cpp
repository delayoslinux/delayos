// 하는 일: 소리 상태 (state.h): 기본 출력 장치, 음량, 음소거, 출력 장치 목록 (PulseAudio / PipeWire-pulse).
//          libpulse 를 셸의 이벤트 루프에 직접 붙여요 (pa_mainloop_api 구현): 스레드 없음, 구독 이벤트로만 깨어나요.
//          CC-24, CC-28, SA-13.
#include "core/log.h"
#include "core/loop.h"
#include "tray/state.h"
#include <cstring>
#include <ctime>
#include <pulse/pulseaudio.h>
#include <sys/epoll.h>

// libpulse declares these opaque types at global scope: define them there
struct pa_io_event { int fd, wid; pa_io_event_cb_t cb; void *ud; pa_io_event_destroy_cb_t dcb; };
struct pa_time_event { int tid; pa_time_event_cb_t cb; void *ud; pa_time_event_destroy_cb_t dcb; timeval tv; bool dead; };
struct pa_defer_event { bool on, queued, dead; pa_defer_event_cb_t cb; void *ud; pa_defer_event_destroy_cb_t dcb; };

// libpulse marks monotonic times with this bit in tv_usec (pulsecore/core-rtclock.h, not installed)
#ifndef PA_TIMEVAL_RTCLOCK
#define PA_TIMEVAL_RTCLOCK ((time_t)(1LU << 30))
#endif

namespace ds::s3::st {
namespace {

// ---------------- pa_mainloop_api on ds::Loop
pa_mainloop_api g_api;

uint32_t to_epoll(pa_io_event_flags_t f) {
    return (f & PA_IO_EVENT_INPUT ? uint32_t(EPOLLIN) : 0u) | (f & PA_IO_EVENT_OUTPUT ? uint32_t(EPOLLOUT) : 0u);
}
pa_io_event *io_new(pa_mainloop_api *a, int fd, pa_io_event_flags_t f, pa_io_event_cb_t cb, void *ud) {
    auto *e = new pa_io_event{fd, -1, cb, ud, nullptr};
    e->wid = Loop::get().watch(fd, to_epoll(f), [e, a](uint32_t ev) {
        int fl = (ev & EPOLLIN ? PA_IO_EVENT_INPUT : 0) | (ev & EPOLLOUT ? PA_IO_EVENT_OUTPUT : 0) |
                 (ev & EPOLLHUP ? PA_IO_EVENT_HANGUP : 0) | (ev & EPOLLERR ? PA_IO_EVENT_ERROR : 0);
        e->cb(a, e, e->fd, pa_io_event_flags_t(fl), e->ud);
    });
    return e;
}
void io_enable(pa_io_event *e, pa_io_event_flags_t f) { Loop::get().modify(e->wid, to_epoll(f)); }
void io_free(pa_io_event *e) {
    Loop::get().unwatch(e->wid);
    if (e->dcb) e->dcb(&g_api, e, e->ud);
    delete e;
}
void io_set_destroy(pa_io_event *e, pa_io_event_destroy_cb_t cb) { e->dcb = cb; }

int ms_until(const timeval *tv) {
    // libpulse marks monotonic times with PA_TIMEVAL_RTCLOCK in tv_usec
    bool rt = tv->tv_usec & PA_TIMEVAL_RTCLOCK;
    int64_t want = int64_t(tv->tv_sec) * 1000000 + (tv->tv_usec & ~PA_TIMEVAL_RTCLOCK);
    timespec ts;
    clock_gettime(rt ? CLOCK_MONOTONIC : CLOCK_REALTIME, &ts);
    int64_t now = int64_t(ts.tv_sec) * 1000000 + ts.tv_nsec / 1000;
    int64_t d = want - now;
    return d <= 0 ? 0 : int((d + 999) / 1000);
}
void time_arm(pa_time_event *e) {
    if (e->tid >= 0) Loop::get().cancel(e->tid);
    e->tid = Loop::get().after(ms_until(&e->tv), [e] {
        e->tid = -1;
        e->cb(&g_api, e, &e->tv, e->ud);
    });
}
pa_time_event *time_new(pa_mainloop_api *, const timeval *tv, pa_time_event_cb_t cb, void *ud) {
    auto *e = new pa_time_event{-1, cb, ud, nullptr, {}, false};
    if (tv) { e->tv = *tv; time_arm(e); }
    return e;
}
void time_restart(pa_time_event *e, const timeval *tv) {
    if (!tv) { if (e->tid >= 0) Loop::get().cancel(e->tid); e->tid = -1; return; }
    e->tv = *tv;
    time_arm(e);
}
void time_free(pa_time_event *e) {
    if (e->tid >= 0) Loop::get().cancel(e->tid);
    if (e->dcb) e->dcb(&g_api, e, e->ud);
    delete e;
}
void time_set_destroy(pa_time_event *e, pa_time_event_destroy_cb_t cb) { e->dcb = cb; }

void defer_run(pa_defer_event *e);
void defer_queue(pa_defer_event *e) {
    if (e->queued) return;
    e->queued = true;
    Loop::get().defer([e] { defer_run(e); });
}
void defer_run(pa_defer_event *e) {
    e->queued = false;
    if (e->dead) { if (e->dcb) e->dcb(&g_api, e, e->ud); delete e; return; }
    if (!e->on) return;
    e->cb(&g_api, e, e->ud);
    if (e->dead) { if (e->dcb) e->dcb(&g_api, e, e->ud); delete e; return; }
    // still enabled: run again after the loop has polled (libpulse disables it once its io is done);
    // re-deferring at once would keep ds::Loop from ever reaching epoll_wait and starve the socket
    if (e->on) { e->queued = true; Loop::get().after(0, [e] { defer_run(e); }); }
}
pa_defer_event *defer_new(pa_mainloop_api *, pa_defer_event_cb_t cb, void *ud) {
    auto *e = new pa_defer_event{true, false, false, cb, ud, nullptr};
    defer_queue(e);
    return e;
}
void defer_enable(pa_defer_event *e, int b) { e->on = b; if (b) defer_queue(e); }
void defer_free(pa_defer_event *e) {
    e->dead = true;
    e->on = false;
    if (!e->queued) { if (e->dcb) e->dcb(&g_api, e, e->ud); delete e; }
}
void defer_set_destroy(pa_defer_event *e, pa_defer_event_destroy_cb_t cb) { e->dcb = cb; }
void quit(pa_mainloop_api *, int) {}

// ---------------- state
pa_context *g_ctx = nullptr;
Audio g_au;
pa_cvolume g_cv;          // the default sink's channel volumes (kept for set: balance is preserved)
bool g_info_queued = false;
int g_retry = -1;

void publish() { audio_changed.emit(); }

void on_sink(pa_context *, const pa_sink_info *i, int eol, void *ud) {
    auto *list = static_cast<std::vector<Sink> *>(ud);
    if (eol) {
        g_au.sinks.swap(*list);
        delete list;
        g_au.ready = true;
        bool found = false;
        for (auto &s : g_au.sinks) if (s.name == g_au.def) found = true;
        g_au.sink = found;
        publish();
        return;
    }
    if (!i) return;
    list->push_back({i->name ? i->name : "", i->description ? i->description : (i->name ? i->name : "")});
    if (g_au.def == (i->name ? i->name : "")) {
        g_cv = i->volume;
        g_au.vol = float(pa_cvolume_max(&i->volume)) / float(PA_VOLUME_NORM);
        g_au.muted = i->mute;
    }
}
void on_server(pa_context *c, const pa_server_info *i, void *) {
    g_au.def = i && i->default_sink_name ? i->default_sink_name : "";
    pa_operation *o = pa_context_get_sink_info_list(c, on_sink, new std::vector<Sink>);
    if (o) pa_operation_unref(o);
}
void query() {
    g_info_queued = false;
    if (!g_ctx || pa_context_get_state(g_ctx) != PA_CONTEXT_READY) return;
    pa_operation *o = pa_context_get_server_info(g_ctx, on_server, nullptr);
    if (o) pa_operation_unref(o);
}
void queue_query() {
    if (g_info_queued) return;
    g_info_queued = true;
    Loop::get().defer(query);
}
void on_event(pa_context *, pa_subscription_event_type_t, uint32_t, void *) { queue_query(); }

void connect();
void on_state(pa_context *c, void *) {
    switch (pa_context_get_state(c)) {
    case PA_CONTEXT_READY: {
        pa_context_set_subscribe_callback(c, on_event, nullptr);
        pa_operation *o = pa_context_subscribe(c, pa_subscription_mask_t(PA_SUBSCRIPTION_MASK_SINK | PA_SUBSCRIPTION_MASK_SERVER), nullptr, nullptr);
        if (o) pa_operation_unref(o);
        queue_query();
        break;
    }
    case PA_CONTEXT_FAILED:
    case PA_CONTEXT_TERMINATED:
        // the sound server restarted (pipewire-pulse): reconnect once it is back; no polling while it is up
        g_au = Audio();
        publish();
        pa_context_unref(c);
        g_ctx = nullptr;
        if (g_retry < 0) g_retry = Loop::get().after(2000, [] { g_retry = -1; connect(); });
        break;
    default: break;
    }
}
void connect() {
    pa_proplist *p = pa_proplist_new();
    pa_proplist_sets(p, PA_PROP_APPLICATION_NAME, "DelayOS shell");
    pa_proplist_sets(p, PA_PROP_APPLICATION_ID, "org.delayos.shell");
    pa_proplist_sets(p, PA_PROP_APPLICATION_ICON_NAME, "audio-volume-high");
    g_ctx = pa_context_new_with_proplist(&g_api, "DelayOS shell", p);
    pa_proplist_free(p);
    if (!g_ctx) return;
    pa_context_set_state_callback(g_ctx, on_state, nullptr);
    if (pa_context_connect(g_ctx, nullptr, pa_context_flags_t(PA_CONTEXT_NOAUTOSPAWN | PA_CONTEXT_NOFAIL), nullptr) < 0) {
        pa_context_unref(g_ctx);
        g_ctx = nullptr;
    }
}
}

void start_audio() {
    g_api.userdata = nullptr;
    g_api.io_new = io_new; g_api.io_enable = io_enable; g_api.io_free = io_free; g_api.io_set_destroy = io_set_destroy;
    g_api.time_new = time_new; g_api.time_restart = time_restart; g_api.time_free = time_free; g_api.time_set_destroy = time_set_destroy;
    g_api.defer_new = defer_new; g_api.defer_enable = defer_enable; g_api.defer_free = defer_free; g_api.defer_set_destroy = defer_set_destroy;
    g_api.quit = quit;
    connect();
}

const Audio &audio() { return g_au; }

void vol_set(float v) {
    if (!g_ctx || !g_au.sink) return;
    if (v < 0) v = 0;
    pa_volume_t want = pa_volume_t(v * PA_VOLUME_NORM + .5f);
    pa_cvolume cv = g_cv;
    if (!pa_cvolume_valid(&cv)) pa_cvolume_set(&cv, 2, want);
    else pa_cvolume_scale(&cv, want);   // keeps the balance between channels
    g_cv = cv;
    g_au.vol = v;
    pa_operation *o = pa_context_set_sink_volume_by_name(g_ctx, g_au.def.c_str(), &cv, nullptr, nullptr);
    if (o) pa_operation_unref(o);
    // CC-24: moving above 0 unmutes
    if (v > 0 && g_au.muted) mute_set(false);
}
void mute_set(bool m) {
    if (!g_ctx || !g_au.sink) return;
    g_au.muted = m;
    pa_operation *o = pa_context_set_sink_mute_by_name(g_ctx, g_au.def.c_str(), m, nullptr, nullptr);
    if (o) pa_operation_unref(o);
    audio_changed.emit();
}
void sink_set_default(const std::string &name) {
    if (!g_ctx) return;
    pa_operation *o = pa_context_set_default_sink(g_ctx, name.c_str(), nullptr, nullptr);
    if (o) pa_operation_unref(o);
}
}
