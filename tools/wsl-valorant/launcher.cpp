// SPDX-License-Identifier: GPL-3.0-only
#include <gtk/gtk.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <cstring>
#include <string>
#include "status.h"

namespace {
std::string home;
bool korean;
const char *tr(const char *ko, const char *en) { return korean ? ko : en; }

const char *message(int status) {
    switch (status) {
        case READY: return tr("Riot 클라이언트 서명 확인됨", "Riot Client signature verified");
        case NO_LINK: return tr("Windows 시작 메뉴에서 발로란트를 찾을 수 없어요.",
                                "VALORANT is missing from the Windows Start menu.");
        case BAD_LINK: return tr("Riot 클라이언트에서 바로가기를 다시 만드세요.",
                                 "Recreate the shortcut in Riot Client.");
        case NO_CLIENT: return tr("Riot 클라이언트 설치 경로를 확인하세요.",
                                  "Check the Riot Client installation.");
        case BAD_SIGNATURE: return tr("Riot 서명을 확인할 수 없어 실행을 중단했어요.",
                                      "Could not verify the Riot signature. Launch blocked.");
        case START_FAILED: return tr("Windows에서 Riot 클라이언트를 열지 못했어요.",
                                     "Windows could not open Riot Client.");
        case TIMED_OUT: return tr("Windows 응답이 늦어지고 있어요. 작업 표시줄을 확인하세요.",
                                  "Response timed out. Check the Windows taskbar.");
        default: return tr("Windows와 연결할 수 없어요. WSL 환경을 확인하세요.",
                           "Cannot reach Windows. Check WSL interop.");
    }
}

// Only use Windows interop. Never fall back to a generic .exe handler on Linux.
bool interop() {
    utsname os{};
    struct stat endpoint{};
    auto socket = g_getenv("WSL_INTEROP");
    if (uname(&os) != 0 || !strstr(os.release, "microsoft") ||
        !socket || stat(socket, &endpoint) != 0 || !S_ISSOCK(endpoint.st_mode))
        return false;
    gchar *handler = nullptr;
    if (!g_file_get_contents("/proc/sys/fs/binfmt_misc/WSLInterop", &handler, nullptr, nullptr))
        return false;
    bool ok = g_str_has_prefix(handler, "enabled\ninterpreter /init\n");
    g_free(handler);
    return ok;
}

struct Dispatch {
    GMainLoop *loop;
    GSubprocess *process;
    bool expired = false;
};
int dispatch(bool play) {
    if (!interop()) return NO_WINDOWS;
    auto helper = home + "/riot-host.exe";
    auto proc = g_subprocess_new(G_SUBPROCESS_FLAGS_NONE, nullptr, helper.c_str(),
                                 play ? "--play" : "--check", nullptr);
    if (!proc) return NO_WINDOWS;
    Dispatch d{g_main_loop_new(nullptr, false), proc};
    auto timer = g_timeout_add_seconds(12, [](gpointer data) -> gboolean {
        auto &job = *static_cast<Dispatch *>(data);
        job.expired = true;
        g_subprocess_force_exit(job.process); // Only the short-lived verifier.
        return G_SOURCE_REMOVE;
    }, &d);
    g_subprocess_wait_async(proc, nullptr, [](GObject *source, GAsyncResult *res, gpointer data) {
        g_subprocess_wait_finish(G_SUBPROCESS(source), res, nullptr);
        g_main_loop_quit(static_cast<Dispatch *>(data)->loop);
    }, &d);
    g_main_loop_run(d.loop);
    if (!d.expired) g_source_remove(timer);
    int result = d.expired ? TIMED_OUT : !g_subprocess_get_if_exited(proc) ? NO_WINDOWS :
                 g_subprocess_get_exit_status(proc);
    g_main_loop_unref(d.loop);
    g_object_unref(proc);
    return result;
}

GtkWidget *window, *action, *status, *indicator;
bool ready = false, busy = false, closed = false;

void run_action(bool play) {
    if (busy || closed) return;
    busy = true;
    gtk_widget_set_sensitive(action, false);
    gtk_widget_set_name(indicator, "waiting");
    gtk_button_set_label(GTK_BUTTON(action), play ? tr("여는 중…", "Opening…") :
                         tr("확인 중…", "Checking…"));
    gtk_label_set_text(GTK_LABEL(status), play ? tr("Windows에서 실행 중", "Opening in Windows") :
                       tr("Riot 클라이언트 확인 중", "Checking Riot Client"));
    int result = dispatch(play);
    busy = false;
    if (closed) return;
    ready = result == READY;
    if (ready && play) {
        gtk_widget_destroy(window);
        return;
    }
    gtk_widget_set_name(indicator, ready ? "ok" : "warning");
    gtk_label_set_text(GTK_LABEL(status), message(result));
    gtk_button_set_label(GTK_BUTTON(action), ready ? tr("▶   플레이", "▶   Play") :
                         tr("다시 확인", "Check again"));
    gtk_widget_set_sensitive(action, true);
    gtk_widget_grab_focus(action);
}

GtkWidget *pack(GtkWidget *box, GtkWidget *child, const char *name, bool expand = false) {
    gtk_widget_set_name(child, name);
    gtk_box_pack_start(GTK_BOX(box), child, expand, expand, 0);
    return child;
}
GtkWidget *row(GtkWidget *box, const char *name, int gap) {
    return pack(box, gtk_box_new(GTK_ORIENTATION_HORIZONTAL, gap), name);
}
GtkWidget *picture(const std::string &path, int size) {
    auto pix = gdk_pixbuf_new_from_file_at_scale(path.c_str(), size, size, true, nullptr);
    if (!pix) return nullptr;
    auto img = gtk_image_new_from_pixbuf(pix);
    g_object_unref(pix);
    return img;
}
GtkWidget *label(GtkWidget *box, const char *text, const char *name, bool expand = false) {
    auto widget = pack(box, gtk_label_new(text), name, expand);
    gtk_label_set_xalign(GTK_LABEL(widget), 0);
    return widget;
}

void ui() {
    auto css = gtk_css_provider_new();
    auto style = home + "/assets/game.css";
    gtk_css_provider_load_from_path(css, style.c_str(), nullptr);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(css),
                                              GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);
    window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(window), "DelayOS · VALORANT");
    gtk_window_set_icon_from_file(GTK_WINDOW(window), (home + "/assets/delayos.png").c_str(), nullptr);
    gtk_window_set_position(GTK_WINDOW(window), GTK_WIN_POS_CENTER);
    gtk_window_set_resizable(GTK_WINDOW(window), false);
    gtk_widget_set_name(window, "game");
    auto header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 9);
    gtk_widget_set_name(header, "header");
    auto logo = picture(home + "/assets/delayos.png", 24);
    if (logo) pack(header, logo, "logo");
    label(header, "DelayOS", "brand", true);
    auto close = pack(header, gtk_button_new_from_icon_name("window-close-symbolic",
                                                           GTK_ICON_SIZE_BUTTON), "close");
    gtk_widget_set_tooltip_text(close, tr("닫기", "Close"));
    gtk_widget_set_valign(close, GTK_ALIGN_CENTER);
    gtk_widget_set_can_focus(close, false);
    gtk_window_set_titlebar(GTK_WINDOW(window), header);
    auto body = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_name(body, "body");
    gtk_widget_set_size_request(body, 516, -1);
    gtk_container_add(GTK_CONTAINER(window), body);
    auto game = row(body, "title", 17);
    // Display the user's installed icon. No Riot artwork is bundled.
    auto icon = picture("/mnt/c/ProgramData/Riot Games/Metadata/valorant.live/valorant.live.ico", 62);
    if (icon) pack(game, icon, "icon");
    auto titles = pack(game, gtk_box_new(GTK_ORIENTATION_VERTICAL, 0), "titles");
    label(titles, tr("발로란트", "VALORANT"), "name");
    label(titles, "Riot Games   ·   Windows", "detail");
    auto controls = row(body, "controls", 0);
    action = pack(controls, gtk_button_new_with_label(tr("확인 중…", "Checking…")), "action");
    gtk_widget_set_sensitive(action, false);
    auto footer = row(body, "footer", 8);
    indicator = pack(footer, gtk_box_new(GTK_ORIENTATION_VERTICAL, 0), "waiting");
    gtk_widget_set_valign(indicator, GTK_ALIGN_CENTER);
    gtk_widget_set_size_request(indicator, 7, 7);
    status = label(footer, "", "status", true);
    gtk_label_set_line_wrap(GTK_LABEL(status), true);
    gtk_label_set_max_width_chars(GTK_LABEL(status), 49);

    g_signal_connect_swapped(close, "clicked", G_CALLBACK(gtk_widget_destroy), window);
    g_signal_connect(action, "clicked", G_CALLBACK(+[](GtkButton *, gpointer) {
        run_action(ready);
    }), nullptr);
    g_signal_connect(window, "key-press-event", G_CALLBACK(+[](GtkWidget *widget, GdkEventKey *ev,
                                                               gpointer) -> gboolean {
        if (ev->keyval != GDK_KEY_Escape) return FALSE;
        gtk_widget_destroy(widget);
        return TRUE;
    }), nullptr);
    g_signal_connect(window, "destroy", G_CALLBACK(+[](GtkWidget *, gpointer) {
        closed = true;
        gtk_main_quit();
    }), nullptr);
    gtk_widget_show_all(window);
    g_idle_add([](gpointer) -> gboolean { run_action(false); return G_SOURCE_REMOVE; }, nullptr);
    gtk_main();
}
}

int main(int argc, char **argv) {
    auto exe = g_file_read_link("/proc/self/exe", nullptr);
    if (!exe) return NO_WINDOWS;
    auto folder = g_path_get_dirname(exe);
    home = folder;
    g_free(folder);
    g_free(exe);
    std::string mode = argc == 2 ? argv[1] : "";
    if (argc > 2 || (argc == 2 && mode != "--check" && mode != "--play" &&
                     mode != "--ko" && mode != "--en")) {
        g_printerr("delay-valorant [--check|--play|--ko|--en]\n");
        return USAGE_ERROR;
    }
    korean = mode == "--ko" || (mode != "--en" && g_str_has_prefix(g_get_language_names()[0], "ko"));
    if (mode == "--play" || mode == "--check") {
        const int result = dispatch(mode == "--play");
        if (mode == "--check" || result != READY) g_print("%s\n", message(result));
        if (mode == "--play" && result != READY && gtk_init_check(nullptr, nullptr)) {
            auto dialog = gtk_message_dialog_new(nullptr, GTK_DIALOG_MODAL, GTK_MESSAGE_WARNING,
                                                  GTK_BUTTONS_CLOSE, "%s", message(result));
            gtk_window_set_title(GTK_WINDOW(dialog), "DelayOS · VALORANT");
            gtk_dialog_run(GTK_DIALOG(dialog));
            gtk_widget_destroy(dialog);
        }
        return result;
    }
    gtk_init(nullptr, nullptr);
    ui();
    return 0;
}
