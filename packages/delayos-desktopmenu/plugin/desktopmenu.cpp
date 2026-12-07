// SPDX-License-Identifier: GPL-2.0-or-later
// 하는 일: 빈 바탕 화면을 우클릭하면 DelayOS 메뉴(DesktopMenu.qml)를 한 번 만들어 두고 띄워 주는 Plasma 플러그인이에요.
// 부르는 곳: plasmashell 이 바탕 화면 우클릭 때 불러요. 연결은 plasma-org.kde.plasma.desktop-appletsrc 의 [ActionPlugins][0]
//           (etc/skel 과 etc/xdg/plasma-workspace/env/delay-desktop-menu.sh 가 써 넣어요).
// DelayOS desktop right-click menu: a Plasma containment action (org.delayos.desktopmenu).
//
// Plasma runs a containment action that has exactly one action as a single action: on a right-click of the
// empty desktop it puts the global cursor position into the action's data and triggers it
// (libplasma, PlasmoidItem::eventFilter). The action opens the DelayOS menu, a QML component
// (/usr/share/delayos/shell/desktopmenu/DesktopMenu.qml) created once in the desktop's own QML engine.
// Before every popup it gets
//   config        the containment's configuration (Folder View: iconSize, sortMode, url, ...)
//   folderActions the containment's contextual actions (Folder View's newMenu, paste, undo, emptyTrash,
//                 which the QML finds by objectName); contextualActionsAboutToShow() lets Folder View
//                 update their enabled state first
// and is opened with popupAtGlobal(x, y, screenGeometry).

#include <KPluginFactory>
#include <Plasma/Containment>
#include <Plasma/ContainmentActions>
#include <PlasmaQuick/AppletQuickItem>

#include <QAction>
#include <QGuiApplication>
#include <QPointer>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QScreen>
#include <QUrl>

using namespace Qt::StringLiterals;

static const auto MenuQml = u"/usr/share/delayos/shell/desktopmenu/DesktopMenu.qml"_s;

class DesktopMenu : public Plasma::ContainmentActions
{
    Q_OBJECT
public:
    DesktopMenu(QObject *parent, const QVariantList &args)
        : Plasma::ContainmentActions(parent, args)
        , m_action(new QAction(this))
    {
        connect(m_action, &QAction::triggered, this, [this] {
            open(m_action->data().toPointF().toPoint());
        });
    }

    // one action: Plasma triggers it directly instead of showing a QMenu
    QList<QAction *> contextualActions() override
    {
        return {m_action};
    }

private:
    QObject *menu(Plasma::Containment *c)
    {
        // 주의(성능): 이걸 바꾸면 느려져요 — 메뉴 QML 은 한 번만 만들고 계속 다시 써요. 우클릭마다 새로 만들면 훨씬 늦게 떠요
        if (m_menu) {
            return m_menu;
        }
        auto *item = PlasmaQuick::AppletQuickItem::itemForApplet(c);
        QQmlEngine *engine = item ? qmlEngine(item) : nullptr;
        if (!engine) {
            qWarning() << "delayos desktopmenu: the desktop has no QML engine yet";
            return nullptr;
        }
        QQmlComponent component(engine, QUrl::fromLocalFile(MenuQml), this);
        QObject *obj = component.create(engine->rootContext());
        if (!obj) {
            qWarning().noquote() << "delayos desktopmenu:" << component.errorString();
            return nullptr;
        }
        // owned by the containment item: it goes when the desktop goes
        obj->setParent(item);
        m_menu = obj;
        return obj;
    }

    void open(const QPoint &globalPos)
    {
        Plasma::Containment *c = containment();
        if (!c) {
            return;
        }
        QObject *m = menu(c);
        if (!m) {
            return;
        }
        // Folder View updates its actions (paste, undo, ...) for this click
        // 순서 중요: 이 신호를 먼저 보내야 Folder View 가 붙여넣기/실행 취소 상태를 새로 고쳐요. 목록은 그 다음에 읽어요
        Q_EMIT c->contextualActionsAboutToShow();
        QVariantList actions;
        const auto list = c->contextualActions();
        for (QAction *a : list) {
            actions.append(QVariant::fromValue<QObject *>(a));
        }
        m->setProperty("config", c->property("configuration"));
        m->setProperty("folderActions", actions);

        QScreen *screen = QGuiApplication::screenAt(globalPos);
        if (!screen) {
            screen = QGuiApplication::primaryScreen();
        }
        const QRectF geometry = screen ? QRectF(screen->geometry()) : QRectF();
        QMetaObject::invokeMethod(m, "popupAtGlobal",
                                  Q_ARG(QVariant, QVariant(globalPos.x())),
                                  Q_ARG(QVariant, QVariant(globalPos.y())),
                                  Q_ARG(QVariant, QVariant(geometry)));
    }

    QAction *m_action;
    QPointer<QObject> m_menu;
};

K_PLUGIN_CLASS_WITH_JSON(DesktopMenu, "org.delayos.desktopmenu.json")

#include "desktopmenu.moc"
