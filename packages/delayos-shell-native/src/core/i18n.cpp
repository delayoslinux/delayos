// 하는 일: i18n.h 구현.
#include "core/i18n.h"
#include <clocale>
#include <cstdlib>
#include <cstring>

#ifndef LOCALEDIR
#define LOCALEDIR "/usr/share/locale"
#endif

namespace ds::i18n {
static char g_lang[16] = "en";
static bool g_rtl = false;

static void detect() {
    const char *l = getenv("LANGUAGE");
    if (!l || !*l) l = setlocale(LC_MESSAGES, nullptr);
    if (!l || !*l || !strcmp(l, "C") || !strcmp(l, "POSIX")) l = "en";
    size_t n = strcspn(l, "_.@:");
    if (n >= sizeof g_lang) n = sizeof g_lang - 1;
    memcpy(g_lang, l, n);
    g_lang[n] = 0;
    static const char *rtl_langs[] = {"ar", "he", "fa", "ur", "ps", "sd", "ug", "yi", "dv", "ckb"};
    g_rtl = false;
    for (auto r : rtl_langs) if (!strcmp(g_lang, r)) g_rtl = true;
}

void init() {
    setlocale(LC_ALL, "");
    bindtextdomain("delay-shell-native", LOCALEDIR);
    bind_textdomain_codeset("delay-shell-native", "UTF-8");
    detect();
}
void reload() {
    setlocale(LC_ALL, "");
    // gettext caches translations per language; touching the domain makes it look again
    textdomain(textdomain(nullptr));
    detect();
}
bool rtl() { return g_rtl; }
const char *lang() { return g_lang; }
}
