# DelayOS desktop right-click menu: Plasma containment action org.delayos.desktopmenu
cmake_minimum_required(VERSION 3.22)
project(delayos-desktopmenu LANGUAGES CXX)

set(QT_MIN_VERSION 6.8)
set(KF_MIN_VERSION 6.8)
find_package(ECM ${KF_MIN_VERSION} REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH})

include(KDEInstallDirs)
include(KDECMakeSettings)
include(KDECompilerSettings NO_POLICY_SCOPE)

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Core Gui Qml Quick)
find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS CoreAddons)
find_package(Plasma REQUIRED)
find_package(PlasmaQuick REQUIRED)

kcoreaddons_add_plugin(org.delayos.desktopmenu
    SOURCES desktopmenu.cpp
    INSTALL_NAMESPACE "plasma/containmentactions"
)
target_link_libraries(org.delayos.desktopmenu
    Qt6::Gui Qt6::Qml Qt6::Quick
    KF6::CoreAddons
    Plasma::Plasma
    Plasma::PlasmaQuick
)
