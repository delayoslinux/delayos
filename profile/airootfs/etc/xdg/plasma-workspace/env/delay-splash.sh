if [ -n "$DELAY_STOCK" ]; then return 0; fi  # recovery session: plain KDE
# 하는 일: 네이티브 셸(Delay Shell) 사용자는 로그인 스플래시(ksplash)를 끄고, 예전 QML 셸로 돌아가면 다시 켜요.
# 부르는 곳: startplasma (로그인 때, ksplash 를 띄우기 전에 이 폴더의 *.sh 를 읽어요).
# Why: the native shell draws the desktop and the dock before the splash (ksplashqml, a QML scene) has even
# loaded. The splash then appeared over the finished desktop and faded out (12-14, VM, 3 logins: desktop + dock
# +1.6-1.9 s after login, splash shown and closed at +2.5-2.7 s), and its QML loading took CPU from KWin and
# the shell while they started. The QML shell keeps the splash: its desktop comes after it.
# 주의(성능): 이걸 바꾸면 느려져요 — 평소 로그인은 파일 검사 두 번뿐이에요. kwriteconfig6 는 셸을 바꾼 뒤 한 번만 떠요.
_ks_d="${XDG_CONFIG_HOME:-$HOME/.config}/delayos"
if [ -e "$_ks_d/shell-native" ]; then
    if [ ! -e "$_ks_d/ksplash-off" ]; then
        kwriteconfig6 --file ksplashrc --group KSplash --key Engine None && : > "$_ks_d/ksplash-off"
    fi
elif [ -e "$_ks_d/ksplash-off" ]; then
    # back on the QML shell: the splash again (the look-and-feel's own engine)
    kwriteconfig6 --file ksplashrc --group KSplash --key Engine KSplashQML && rm -f "$_ks_d/ksplash-off"
fi
unset _ks_d
