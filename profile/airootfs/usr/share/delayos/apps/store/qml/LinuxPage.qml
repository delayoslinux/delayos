// 하는 일: 스토어 "리눅스 앱" 화면이에요. Debian·Ubuntu·Fedora 앱을 찾고 설치하고 지워요.
// 부르는 곳: store/qml/main.qml (linuxPage)
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C
import DelayUI
import DelaySys

// Store page "리눅스 앱": apps of Debian, Ubuntu and Fedora (Distrobox + Podman, linuxapps.py / delay-linuxapp).
// The container is made at the first install of a distribution, every app gets a Start-menu entry, the container
// runs only while one of its apps is open, and it is removed together with its last app.
// Plain words on the page ("Linux 앱 지원", "다른 Linux 시스템의 앱"): container, image, Distrobox and Podman are
// named only under 고급 at the bottom. Without Distrobox + Podman (Lite) one button installs them
// (installer job "__linuxsupport__").
Flickable {
    id: page
    property var st: null                // linuxapps.status()
    property string distro: "debian"
    property var cat: []                 // linuxapps.catalog(distro)
    property var found: []               // linuxapps.search(distro, q)
    property string q: ""
    property bool searching: false
    property var usage: null             // linuxapps.usage(): only asked when a container exists
    property var jobs: ({})              // "distro:pkg" -> { kind, frac, text }
    readonly property var ds: st ? st.distros.filter(function(d) { return d.id === page.distro })[0] : null
    readonly property var mine: ds ? ds.apps : []
    contentHeight: col.implicitHeight + 70
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    C.ScrollBar.vertical: C.ScrollBar { contentItem: Rectangle { implicitWidth: 4; radius: 2; color: Qt.rgba(0.5,0.5,0.5,0.4) } }

    function fmt(b) { return b >= 1073741824 ? (b / 1073741824).toFixed(1) + " GB" : Math.max(1, Math.round(b / 1048576)) + " MB" }
    function key(pkg) { return page.distro + ":" + pkg }
    function isMine(pkg) { return page.mine.some(function(a) { return a.pkg === pkg }) }
    // keepUsage: another distribution tab; the disk usage (podman ps --size + podman images, all containers)
    // does not depend on the tab and is not asked again
    // 주의(성능): 이걸 바꾸면 느려져요 — 디스크 사용량은 podman을 실행해야 알 수 있어서 꼭 필요할 때만 물어봐요
    function load(keepUsage) {
        win.call("linuxapps.status", [], function(r) {
            if (r && r.distros && !win.same(r, page.st)) page.st = r
            if (keepUsage) return
            var any = !!(r && r.distros) && r.distros.some(function(d) { return d.exists })
            if (any) win.call("linuxapps.usage", [], function(u) { if (u && u.distros && !win.same(u, page.usage)) page.usage = u })
            else page.usage = null
        })
        win.call("linuxapps.catalog", [page.distro], function(r) { if (Array.isArray(r) && !win.same(r, page.cat)) { page.cat = r; listIn.play() } })
    }
    function pick(id) { distro = id; found = []; q = ""; filterField.text = ""; load(true) }
    // kept by the Store once built (KeptPage in main.qml): shown again, it starts as a new page would
    function reshow() { contentY = 0; filterField.text = ""; found = []; q = ""; load() }
    Component.onCompleted: load()

    function setJob(k, v) { var j = Object.assign({}, page.jobs); if (v) j[k] = v; else delete j[k]; page.jobs = j; win.lxBusy = Object.keys(j).length > 0 }
    function run(kind, pkg) {
        setJob(key(pkg), { kind: kind, frac: 0, text: kind === "install" ? qsTr("준비하는 중…") : qsTr("제거하는 중…") })
        sys.spawn("lx:" + kind + ":" + page.distro + ":" + pkg, ["delay-linuxapp", kind, page.distro, pkg])
    }
    function open(a) { if (a.files && a.files.length) sys.detach(["gtk-launch", a.files[0].replace(/\.desktop$/, "")]) }
    Connections {
        target: sys
        // 어려운 부분: id 는 "lx:종류:배포판:패키지" 모양이에요. 이걸 잘라서 어느 줄의 진행률인지 찾아요.
        function onProcLine(id, l) {
            if (id.indexOf("lx:") !== 0) return
            var p = id.split(":"), k = p[2] + ":" + p.slice(3).join(":")
            var m = l.match(/^@@ (\d+) (.*)$/)
            if (m && page.jobs[k]) page.setJob(k, { kind: page.jobs[k].kind, frac: parseInt(m[1]) / 100, text: m[2], last: m[2] })
        }
        function onProcDone(id, code) {
            if (id.indexOf("lx:") !== 0) return
            var p = id.split(":"), k = p[2] + ":" + p.slice(3).join(":")
            var last = page.jobs[k] ? page.jobs[k].last : ""
            page.setJob(k, null)
            toast.show(code === 0 ? (p[1] === "install" ? qsTr("설치했습니다. 시작 메뉴에서 열 수 있습니다.") : qsTr("제거했습니다")) : (last || qsTr("완료하지 못했습니다")), code === 0 ? "g:check" : "g:cross")
            page.load()
        }
    }
    // Linux app support installed from this page (or from the .deb / .rpm dialog): the page can be used now
    readonly property var supJob: store.jobs["__linuxsupport__"]
    function installSupport() {
        if (store.jobs["__linuxsupport__"] !== undefined) return
        store.setJob("__linuxsupport__", { frac: 0, text: qsTr("대기 중") })
        installer.install("__linuxsupport__", "repo", "distrobox podman fuse-overlayfs")
    }
    Connections {
        target: installer
        function onFinished(key, ok, msg) {
            if (key !== "__linuxsupport__") return
            page.load()
            if (ok) toast.show(qsTr("Linux 앱 지원을 설치했습니다"), "g:check")
        }
    }
    Timer {
        id: searchTimer; interval: 450
        onTriggered: {
            var t = page.q
            if (t.length < 2) { page.found = []; page.searching = false; return }
            page.searching = true
            win.call("linuxapps.search", [page.distro, t], function(r) { if (t !== page.q) return; page.searching = false; page.found = Array.isArray(r) ? r : []; listIn.play() })
        }
    }
    SAppear { id: listIn; target: lxList }

    // one package: icon tile, name, summary, install / progress / open + remove
    component PkgRow: Rectangle {
        id: row
        property var a: null              // { pkg, name, summary }
        readonly property var job: page.jobs[page.key(a.pkg)]
        readonly property var inst: page.mine.filter(function(x) { return x.pkg === a.pkg })[0]
        width: col.width; height: 64; radius: 8
        color: rma.containsMouse ? Theme.cardHover : Theme.card
        MouseArea { id: rma; anchors.fill: parent; hoverEnabled: true }
        Rectangle { x: 14; y: 14; width: 36; height: 36; radius: 9; color: Theme.dark ? Qt.rgba(1,1,1,0.07) : Qt.rgba(0,0,0,0.05)
            SText { anchors.centerIn: parent; text: row.a.name.charAt(0).toUpperCase(); font.pixelSize: 16; font.weight: Font.DemiBold; color: Theme.accent } }
        Column { x: 62; y: 13; width: parent.width - 62 - 220
            SText { width: parent.width; text: row.a.name; font.weight: Font.DemiBold }
            SText { width: parent.width; role: "sub"; font.pixelSize: 12; text: row.inst ? qsTr("설치됨 · %1용 앱").arg(page.ds.label) : row.a.summary } }
        Item {
            anchors.right: parent.right; anchors.rightMargin: 16; y: 16; width: 200; height: 32
            SButton { visible: !row.job && !row.inst; anchors.right: parent.right; width: 110; height: 32; radius: 8; kind: "accent"; icon: "download"; text: qsTr("설치")
                enabled: !page.st || page.st.tools
                onClicked: page.run("install", row.a.pkg) }
            Loader {
                active: !!row.job; visible: !!row.job
                anchors.left: parent.left; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                sourceComponent: Column {
                    spacing: 5
                    SText { text: row.job ? (row.job.frac > 0 ? Math.round(row.job.frac * 100) + "% · " : "") + row.job.text : ""; role: "sub"; font.pixelSize: 11; width: parent.width }
                    SProgress { width: parent.width; thickness: 2; value: row.job ? row.job.frac : 0; indeterminate: !row.job || row.job.frac <= 0 }
                }
            }
        }
        Item {
            visible: !row.job && !!row.inst
            anchors.right: parent.right; anchors.rightMargin: 16; y: 16; width: 200; height: 32
            SButton { anchors.right: removeBtn.left; anchors.rightMargin: 8; width: 84; height: 32; radius: 8; kind: "accent"; icon: "window-new"; text: qsTr("열기")
                visible: !!row.inst && !!row.inst.files && row.inst.files.length > 0; onClicked: page.open(row.inst) }
            SButton { id: removeBtn; anchors.right: parent.right; width: 100; height: 32; radius: 8; icon: "edit-delete"; text: qsTr("제거"); onClicked: page.run("remove", row.a.pkg) }
        }
    }

    Column {
        id: col
        width: content.width
        spacing: 12

        SText { text: qsTr("리눅스 앱"); font.pixelSize: 28; font.weight: Font.DemiBold }
        Rectangle {
            width: parent.width; height: infoCol.implicitHeight + 28; radius: 10; color: Theme.card
            Column {
                id: infoCol
                x: 16; y: 14; width: parent.width - 32; spacing: 6
                SText { width: parent.width; text: qsTr("Debian, Ubuntu, Fedora의 앱을 그대로"); font.pixelSize: 14; font.weight: Font.DemiBold }
                SText { width: parent.width; role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap; elide: Text.ElideNone; lineHeight: 1.25
                    text: qsTr("다른 Linux 시스템의 앱을 설치하면 시작 메뉴에 나타나고 다른 앱처럼 열 수 있습니다. 앱을 쓰는 동안에만 켜지고 마지막 앱을 닫으면 꺼져서 평소에는 메모리를 쓰지 않습니다. 시스템마다 처음 설치할 때는 필요한 파일을 내려받느라 1~2분 걸리고, 그 시스템의 앱을 모두 제거하면 쓰던 공간도 돌아옵니다.") }
            }
        }
        // Lite: Linux app support (Distrobox + Podman) is not installed: one click installs it
        Rectangle {
            visible: !!page.st && !page.st.tools
            width: parent.width; height: supCol.implicitHeight + 28; radius: 10
            color: Theme.card; border.width: 1; border.color: Theme.accentBorder
            Column {
                id: supCol
                x: 16; y: 14; width: parent.width - 32; spacing: 8
                SText { width: parent.width; wrapMode: Text.Wrap; elide: Text.ElideNone; font.pixelSize: 14; font.weight: Font.DemiBold
                    text: page.supJob ? qsTr("Linux 앱 지원을 설치하는 중입니다") : qsTr("'Linux 앱 지원'이 설치되어 있지 않습니다") }
                SText { visible: !page.supJob; width: parent.width; role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap; elide: Text.ElideNone
                    text: qsTr("이 화면의 앱과 .deb, .rpm 파일을 쓰려면 한 번 설치해야 합니다. 인터넷 연결이 필요합니다.") }
                SButton { visible: !page.supJob; implicitHeight: 34; radius: 17; kind: "accent"; icon: "download"; text: qsTr("설치 (한 번 클릭)")
                    onClicked: page.installSupport() }
                SText { visible: !!page.supJob; width: parent.width; role: "sub"; font.pixelSize: 12; elide: Text.ElideRight
                    text: page.supJob && page.supJob.frac > 0 ? qsTr("설치 중 %1%").arg(Math.round(page.supJob.frac * 100)) : qsTr("준비하는 중…") }
                SProgress { visible: !!page.supJob; width: parent.width; thickness: 3; value: page.supJob ? Math.max(0, page.supJob.frac) : 0
                    indeterminate: !page.supJob || page.supJob.frac <= 0 }
            }
        }

        // distribution tabs
        TabStrip {
            width: parent.width; current: page.distro; onPicked: (id) => page.pick(id)
            model: page.st ? page.st.distros.map(function(d) { return { id: d.id, label: d.label, count: d.apps.length } }) : []
        }

        SField { id: filterField; width: parent.width; implicitHeight: 34; radius: 8
            placeholder: page.ds ? qsTr("%1 패키지 이름으로 찾기 (예: gimp, inkscape, geany)").arg(page.ds.label) : qsTr("패키지 이름으로 찾기")
            onQueryChanged: { page.q = query.trim().toLowerCase(); searchTimer.restart() } }

        // installed through this distribution
        SText { visible: page.mine.length > 0 && page.q === ""; text: qsTr("%1에서 설치한 앱").arg(page.ds ? page.ds.label : ""); font.pixelSize: 17; font.weight: Font.DemiBold; topPadding: 8 }
        Repeater {
            model: page.q === "" ? page.mine : []
            PkgRow { a: ({ pkg: modelData.pkg, name: modelData.name || modelData.pkg, summary: "" }) }
        }

        // search results / recommended
        SText { text: page.q === "" ? qsTr("추천 앱") : qsTr("검색 결과"); font.pixelSize: 17; font.weight: Font.DemiBold; topPadding: 8 }
        SSpinner { visible: page.searching; size: 22; anchors.horizontalCenter: parent.horizontalCenter }
        // in one Column (same spacing) so search answers and another distribution's list fade up as one (swapMs)
        Column {
            id: lxList
            width: parent.width; spacing: 12
            Repeater {
                model: page.q === "" ? page.cat.filter(function(c) { return !page.isMine(c.pkg) }) : page.found
                PkgRow { a: modelData }
            }
        }
        // free text: any package name of the distribution
        PkgRow {
            visible: page.q !== "" && /^[a-z0-9][a-z0-9+.\-]*$/.test(page.q) && !page.found.some(function(f) { return f.pkg === page.q })
            a: ({ pkg: page.q, name: page.q, summary: qsTr("이 이름의 %1 패키지를 직접 설치합니다").arg(page.ds ? page.ds.label : "") })
        }
        SText { visible: page.q !== "" && !page.searching && page.found.length === 0; width: parent.width; role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap; elide: Text.ElideNone
            text: qsTr("목록에서 찾지 못했습니다. 패키지 이름을 알면 위의 '직접 설치'로 설치할 수 있습니다. 인터넷에 연결되어 있지 않으면 추천 앱만 검색됩니다.") }

        // disk usage, in plain words (the parts are under 고급)
        SText { visible: !!page.usage && page.usage.distros.length > 0; text: qsTr("디스크 사용량"); font.pixelSize: 17; font.weight: Font.DemiBold; topPadding: 8 }
        Rectangle {
            visible: !!page.usage && page.usage.distros.length > 0
            width: parent.width; height: diskCol.implicitHeight + 28; radius: 10; color: Theme.card
            Column {
                id: diskCol
                x: 16; y: 14; width: parent.width - 32; spacing: 8
                Repeater {
                    model: page.usage ? page.usage.distros : []
                    Item { width: diskCol.width; height: 22
                        SText { text: modelData.label; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter }
                        SText { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; role: "sub"; font.pixelSize: 12
                            text: page.fmt(modelData.total) }
                    }
                }
                SText { width: parent.width; role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap; elide: Text.ElideNone
                    text: qsTr("합계 %1. 한 시스템의 앱을 모두 제거하면 그 시스템이 쓰던 공간이 돌아옵니다.").arg(page.fmt(page.usage ? page.usage.total : 0)) }
            }
        }

        // 고급: the technical side (Distrobox, Podman, containers, images), for people who want it
        SExpander {
            width: parent.width
            expanded: false
            icon: "configure"
            title: qsTr("고급")
            subtitle: qsTr("기술 정보와 문제 해결")
            SText { Layout.fillWidth: true; role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap; elide: Text.ElideNone; lineHeight: 1.25
                text: qsTr("Linux 앱 지원은 Distrobox와 Podman으로 동작합니다. 시스템마다 컨테이너가 하나씩 만들어지고(이름: delay-debian, delay-ubuntu, delay-fedora), 앱을 실행하는 동안만 켜집니다. 그 시스템의 앱을 모두 제거하면 컨테이너와 이미지도 함께 지워집니다.") }
            Repeater {
                model: page.usage ? page.usage.distros : []
                SText { Layout.fillWidth: true; role: "sub"; font.pixelSize: 12
                    text: modelData.label + ": " + qsTr("이미지 %1 + 앱 %2 = %3").arg(page.fmt(modelData.image)).arg(page.fmt(modelData.container)).arg(page.fmt(modelData.total)) }
            }
            SText { Layout.fillWidth: true; role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap; elide: Text.ElideNone; lineHeight: 1.25
                text: qsTr("'저장 공간이 손상되었습니다'라고 나오면 터미널에서 'podman system reset'으로 Podman 저장소를 초기화한 뒤 앱을 다시 설치하세요. 직접 만든 컨테이너도 함께 지워집니다.") }
            SText { Layout.fillWidth: true; role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap; elide: Text.ElideNone
                text: qsTr("설치 기록: %1").arg("~/.cache/delayos/linuxapps.log") }
        }
    }
}
