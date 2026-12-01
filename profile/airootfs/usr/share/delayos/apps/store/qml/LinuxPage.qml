import QtQuick
import QtQuick.Controls.Basic as C
import DelayUI
import DelaySys

// Store page "다른 리눅스 앱": apps of Debian, Ubuntu and Fedora (Distrobox + Podman, linuxapps.py / delay-linuxapp).
// The container is made at the first install of a distribution, every app gets a Start-menu entry, the container
// runs only while one of its apps is open, and it is removed together with its last app.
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
    function load() {
        win.call("linuxapps.status", [], function(r) {
            if (r && r.distros && !win.same(r, page.st)) page.st = r
            var any = !!r && r.distros.some(function(d) { return d.exists })
            if (any) win.call("linuxapps.usage", [], function(u) { if (u && u.distros && !win.same(u, page.usage)) page.usage = u })
            else page.usage = null
        })
        win.call("linuxapps.catalog", [page.distro], function(r) { if (Array.isArray(r) && !win.same(r, page.cat)) { page.cat = r; listIn.play() } })
    }
    function pick(id) { distro = id; found = []; q = ""; filterField.text = ""; load() }
    // kept by the Store once built (KeptPage in main.qml): shown again, it starts as a new page would
    function reshow() { contentY = 0; filterField.text = ""; found = []; q = ""; load() }
    Component.onCompleted: load()

    function setJob(k, v) { var j = Object.assign({}, page.jobs); if (v) j[k] = v; else delete j[k]; page.jobs = j; win.lxBusy = Object.keys(j).length > 0 }
    function run(kind, pkg) {
        setJob(key(pkg), { kind: kind, frac: 0, text: kind === "install" ? "준비하는 중…" : "제거하는 중…" })
        sys.spawn("lx:" + kind + ":" + page.distro + ":" + pkg, ["delay-linuxapp", kind, page.distro, pkg])
    }
    function open(a) { if (a.files && a.files.length) sys.detach(["gtk-launch", a.files[0].replace(/\.desktop$/, "")]) }
    Connections {
        target: sys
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
            toast.show(code === 0 ? (p[1] === "install" ? "설치했습니다. 시작 메뉴에서 열 수 있습니다." : "제거했습니다") : (last || "완료하지 못했습니다"), code === 0 ? "g:check" : "g:cross")
            page.load()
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
            SText { width: parent.width; role: "sub"; font.pixelSize: 12; text: row.inst ? "설치됨 · " + page.ds.label + " 컨테이너" : row.a.summary } }
        Item {
            anchors.right: parent.right; anchors.rightMargin: 16; y: 16; width: 200; height: 32
            SButton { visible: !row.job && !row.inst; anchors.right: parent.right; width: 110; height: 32; radius: 8; kind: "accent"; icon: "download"; text: "설치"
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
            SButton { anchors.right: removeBtn.left; anchors.rightMargin: 8; width: 84; height: 32; radius: 8; kind: "accent"; icon: "window-new"; text: "열기"
                visible: !!row.inst && !!row.inst.files && row.inst.files.length > 0; onClicked: page.open(row.inst) }
            SButton { id: removeBtn; anchors.right: parent.right; width: 100; height: 32; radius: 8; icon: "edit-delete"; text: "제거"; onClicked: page.run("remove", row.a.pkg) }
        }
    }

    Column {
        id: col
        width: content.width
        spacing: 12

        SText { text: "다른 리눅스 앱"; font.pixelSize: 28; font.weight: Font.DemiBold }
        Rectangle {
            width: parent.width; height: infoCol.implicitHeight + 28; radius: 10; color: Theme.card
            Column {
                id: infoCol
                x: 16; y: 14; width: parent.width - 32; spacing: 6
                SText { width: parent.width; text: "Debian, Ubuntu, Fedora의 앱을 그대로"; font.pixelSize: 14; font.weight: Font.DemiBold }
                SText { width: parent.width; role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap; elide: Text.ElideNone; lineHeight: 1.25
                    text: "배포판마다 컨테이너가 하나씩 만들어지고, 설치한 앱은 시작 메뉴에 나타납니다. 컨테이너는 앱을 실행하는 동안만 켜지고 마지막 앱을 닫으면 꺼져서 평소에는 메모리를 쓰지 않습니다. 앱을 모두 제거하면 컨테이너도 함께 지워집니다. 처음 설치할 때는 이미지를 내려받느라 1~2분 걸립니다." }
            }
        }

        // distribution tabs
        Row {
            spacing: 8
            Repeater {
                model: page.st ? page.st.distros : []
                Rectangle {
                    readonly property bool sel: page.distro === modelData.id
                    height: 34; radius: 17; width: tabRow.implicitWidth + 28
                    color: sel ? Theme.accentSoft : (tma.containsMouse ? Theme.cardHover : Theme.card)
                    border.width: sel ? 1 : 0; border.color: Theme.accentBorder
                    Row { id: tabRow; anchors.centerIn: parent; spacing: 6
                        SText { text: modelData.label; font.pixelSize: 13; font.weight: sel ? Font.DemiBold : Font.Normal; anchors.verticalCenter: parent.verticalCenter }
                        SText { visible: modelData.apps.length > 0; text: modelData.apps.length; role: "sub"; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter } }
                    MouseArea { id: tma; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus); Keys.onPressed: (e) => Theme.keyClick(e, tma); anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.pick(modelData.id) }
                }
            }
        }
        SText { visible: !!page.st && !page.st.tools; width: parent.width; wrapMode: Text.Wrap; elide: Text.ElideNone; color: Theme.accent
            text: "Distrobox와 Podman이 설치되어 있지 않아 이 기능을 쓸 수 없습니다." }

        SField { id: filterField; width: parent.width; implicitHeight: 34; radius: 8
            placeholder: page.ds ? page.ds.label + " 패키지 이름으로 찾기 (예: gimp, inkscape, geany)" : "패키지 이름으로 찾기"
            onQueryChanged: { page.q = query.trim().toLowerCase(); searchTimer.restart() } }

        // installed through this distribution
        SText { visible: page.mine.length > 0 && page.q === ""; text: (page.ds ? page.ds.label : "") + "에서 설치한 앱"; font.pixelSize: 17; font.weight: Font.DemiBold; topPadding: 8 }
        Repeater {
            model: page.q === "" ? page.mine : []
            PkgRow { a: ({ pkg: modelData.pkg, name: modelData.name || modelData.pkg, summary: "" }) }
        }

        // search results / recommended
        SText { text: page.q === "" ? "추천 앱" : "검색 결과"; font.pixelSize: 17; font.weight: Font.DemiBold; topPadding: 8 }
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
            a: ({ pkg: page.q, name: page.q, summary: "이 이름의 " + (page.ds ? page.ds.label : "") + " 패키지를 직접 설치합니다" })
        }
        SText { visible: page.q !== "" && !page.searching && page.found.length === 0; width: parent.width; role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap; elide: Text.ElideNone
            text: "목록에서 찾지 못했습니다. 패키지 이름을 알면 위의 '직접 설치'로 설치할 수 있습니다. 인터넷에 연결되어 있지 않으면 추천 앱만 검색됩니다." }

        // disk usage
        SText { visible: !!page.usage && page.usage.distros.length > 0; text: "디스크 사용량"; font.pixelSize: 17; font.weight: Font.DemiBold; topPadding: 8 }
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
                            text: "이미지 " + page.fmt(modelData.image) + " + 앱 " + page.fmt(modelData.container) + " = " + page.fmt(modelData.total) }
                    }
                }
                SText { width: parent.width; role: "sub"; font.pixelSize: 12; wrapMode: Text.Wrap; elide: Text.ElideNone
                    text: "합계 " + page.fmt(page.usage ? page.usage.total : 0) + ". 앱을 모두 제거하면 그 배포판의 컨테이너와 이미지가 함께 삭제되어 이 공간이 돌아옵니다." }
            }
        }
    }
}
