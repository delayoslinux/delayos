// 하는 일: plasmashell 이 쓰고 놓은 힙 메모리를 OS 에 돌려줘요 (glibc malloc_trim). QML 에서 Mem.trim() 으로 불러요.
// 부르는 곳: DelayShell/LazyPopup.qml (팝업을 닫거나 내린 뒤).
// 12-12: popups opened once and closed again left ~58 MB of free pages inside plasmashell's malloc arenas;
// malloc_trim(0) returns them (measured with gdb on a 4 GB VM: PSS 278 -> 221 MB). It takes a few ms.
#pragma once
#include <QObject>
#include <QtQml/qqmlregistration.h>
#include <malloc.h>

class Mem : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    using QObject::QObject;
    Q_INVOKABLE int trim() { return malloc_trim(0); }
};
