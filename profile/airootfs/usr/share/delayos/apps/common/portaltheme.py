# 하는 일: 파일 열기/저장 창이 Qt 기본 창이 아니라 KDE의 평소 창으로 뜨게 환경 변수를 잠깐 바꿔요.
# 부르는 곳: common/delayapp.py의 run, syskit/syskit.py의 run_app.
"""File dialogs of the DelayOS Qt Quick apps through the XDG portal (round 18).

The apps run a QGuiApplication (no QtWidgets: faster start, less memory). KDE's platform theme only offers its native
file dialog to a QApplication (the dialog is a widget), so QtQuick.Dialogs' FileDialog fell back to Qt's own
QML dialog: black, a different layout, nothing like the rest of the desktop (tester report: Settings › Accounts
› "Choose a picture"). Qt's xdgdesktopportal platform theme wraps the KDE theme (palette, icons, fonts stay the
same) and opens file dialogs through the portal, which xdg-desktop-portal-kde draws as the normal KDE dialog.

use() must run before the application object is created; done() right after it, so that programs started from
the app do not inherit the variable. A QT_QPA_PLATFORMTHEME the user set wins."""
import os

PLUGIN = "/usr/lib/qt6/plugins/platformthemes/libqxdgdesktopportal.so"


# use()는 앱 객체를 만들기 전에, done()은 만든 바로 뒤에 불러야 해요. 순서가 바뀌면 효과가 없어요.
def use():
    """Returns True when it set QT_QPA_PLATFORMTHEME (pass that to done())."""
    if "QT_QPA_PLATFORMTHEME" in os.environ or not os.path.exists(PLUGIN):
        return False
    if not os.path.exists("/usr/share/xdg-desktop-portal/portals/kde.portal"):
        return False
    os.environ["QT_QPA_PLATFORMTHEME"] = "xdgdesktopportal"
    return True


def done(was_set):
    if was_set:
        os.environ.pop("QT_QPA_PLATFORMTHEME", None)
