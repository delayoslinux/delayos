import QtQuick
import QtQuick.Window
import QtQuick.Layouts
import QtQuick.Dialogs
import QtQuick.Controls.Basic as C
import DelayUI
import DelaySys

// 기기: the mice, keyboards and headsets that are plugged in (devback.devices). Settings are applied at once and
// only where they really exist on Linux: DPI / report rate on the mouse through libratbag, pointer speed and flat
// acceleration through KWin, key repeat in kcminputrc, headset features through HeadsetControl. The picture is
// a rendered DelayOS model per kind (assets/<kind>.webp) or the user's own photo of the device.
Item {
    id: page
    objectName: "devPage"
    property var devs: []
    property int sel: 0
    property bool loading: true
    property string tab: "perf"
    readonly property var cur: devs.length ? devs[Math.min(sel, devs.length - 1)] : null
    property var measured: ({})            // device id -> {hz, best} from devback.measure
    property bool measuring: false
    property var photos: ({})              // device id -> file path of the user's own photo
    property var anchorsAll: null
    readonly property string assets: Qt.resolvedUrl("../assets/")
    readonly property string photoCfg: "~/.config/delayos/hub-device-photos.json"

    function localPath(u) { var s = u.toString(); return /^file:\/\/\/[A-Za-z]:/.test(s) ? s.substr(8) : s.replace(/^file:\/\//, "") }
    function load() {
        loading = true
        hub.call("devback.devices", [], function(r) {
            page.loading = false
            if (!Array.isArray(r)) return
            var keep = page.cur ? page.cur.id : ""
            page.devs = r
            var i = r.findIndex(function(d) { return d.id === keep })
            page.sel = i >= 0 ? i : 0
        })
    }
    Component.onCompleted: {
        load()
        try { anchorsAll = JSON.parse(sys.readFile(localPath(assets + "devices.json"))) } catch (e) { anchorsAll = null }
        try { photos = JSON.parse(sys.readFile(photoCfg)) || {} } catch (e2) { photos = {} }
    }
    // batteries change slowly: once a minute while the page is shown
    Timer { interval: 60000; repeat: true; running: page.visible && hub.shown; onTriggered: page.load() }

    function kindName(k) { return k === "mouse" ? qsTr("마우스") : k === "kbd" ? qsTr("키보드") : k === "head" ? qsTr("헤드셋") : qsTr("터치패드") }
    function setDev(patch) { var d = Object.assign({}, cur, patch), a = devs.slice(); a[sel] = d; devs = a }
    function done(r, what) { if (r && r.ok) toast.show(qsTr("%1 적용했어요").arg(what), "g:check"); else toast.show(qsTr("%1 바꾸지 못했어요").arg(what) + (r && r.error ? ": " + r.error.substr(0, 60) : ""), "g:cross") }

    // ---- device chips ----
    Flow {
        id: chips
        x: 28; y: 22; width: page.width - 56 - scanBtn.width - 16
        spacing: 10
        Repeater {
            model: page.devs
            Rectangle {
                id: chip
                readonly property bool on: index === page.sel
                width: 238; height: 58; radius: Theme.rMd
                color: on ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, Theme.dark ? 0.16 : 0.10) : cma.containsMouse ? Theme.cardHover : Theme.card
                border.width: on ? 1.5 : 1; border.color: on ? Theme.accent : Theme.rim
                Column { x: 14; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 90; spacing: 2
                    SText { text: (modelData.vendor ? modelData.vendor + " " : "") + modelData.name; font.weight: Font.DemiBold; width: parent.width }
                    SText { role: "sub"; text: page.kindName(modelData.kind) + " · " + modelData.conn; width: parent.width } }
                Column { anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; spacing: 2
                    SText { anchors.right: parent.right; visible: !!modelData.pollHz; text: hub.fmtNum(modelData.pollHz || 0) + " Hz"; color: Theme.accentText; font.weight: Font.DemiBold; font.pixelSize: 12 }
                    SText { anchors.right: parent.right; visible: !!modelData.battery; text: modelData.battery ? (modelData.battery.charging ? "⚡" : "") + modelData.battery.level + "%" : ""; role: "sub" } }
                MouseArea { id: cma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.sel = index }
            }
        }
        SText { visible: !page.loading && !page.devs.length; role: "sub"; font.pixelSize: 13; height: 58; verticalAlignment: Text.AlignVCenter
                text: qsTr("연결된 마우스·키보드·헤드셋을 찾지 못했어요") }
    }
    SButton { id: scanBtn; anchors.right: parent.right; anchors.rightMargin: 28; y: 22; implicitHeight: 40; radius: 20; icon: "view-refresh"
              text: page.loading ? qsTr("찾는 중…") : qsTr("다시 찾기"); busy: page.loading; onClicked: page.load() }

    // ---- left: picture with callouts + facts ----
    Item {
        id: left
        x: 28; y: chips.y + chips.height + 18
        width: Math.floor((page.width - 56 - 18) * 0.48); height: page.height - y - 22
        Rectangle {
            id: stage
            width: parent.width; height: Math.min(parent.height * 0.62, width * 0.8)
            radius: Theme.rLg; clip: true
            gradient: Gradient { GradientStop { position: 0; color: Theme.dark ? "#121a35" : "#e9eeff" } GradientStop { position: 1; color: Theme.dark ? "#0a0f1f" : "#d9e1fb" } }
            border.width: 1; border.color: Theme.rim
            Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: parent.height * 0.25; width: parent.width * 0.8; height: parent.height * 0.6; radius: height / 2
                        color: Qt.rgba(0.30, 0.42, 1, Theme.dark ? 0.10 : 0.08) }
            readonly property string kindKey: page.cur ? (page.cur.kind === "kbd" ? "kbd" : page.cur.kind === "head" ? "head" : "mouse") : "mouse"
            readonly property string photo: page.cur && page.photos[page.cur.id] ? page.photos[page.cur.id] : ""
            Image {
                id: devImg
                // square-ish renders (1200x900): fitted to the stage
                anchors.fill: parent; anchors.margins: 8
                fillMode: Image.PreserveAspectFit
                source: !page.cur ? "" : stage.photo ? "file://" + stage.photo : page.assets + stage.kindKey + ".webp"
                sourceSize.width: Math.min(1200, Math.ceil(width * Screen.devicePixelRatio))
                asynchronous: true; smooth: true
            }
            // callouts from the render's anchors (not on the user's photo: its layout is not known)
            readonly property var an: page.anchorsAll && !stage.photo ? page.anchorsAll[stage.kindKey] : null
            readonly property real pw: devImg.paintedWidth
            readonly property real ph: devImg.paintedHeight
            readonly property real pox: devImg.x + (devImg.width - pw) / 2
            readonly property real poy: devImg.y + (devImg.height - ph) / 2
            readonly property var calls: !page.cur ? [] : stage.kindKey === "mouse" ? [
                { k: "b1", t: qsTr("왼쪽 버튼"), side: 0, top: 0.16 }, { k: "b3", t: qsTr("휠 클릭"), side: 0, top: 0.32 },
                { k: "b5", t: qsTr("뒤로 (버튼 4)"), side: 0, top: 0.5 }, { k: "b4", t: qsTr("앞으로 (버튼 5)"), side: 0, top: 0.66 },
                { k: "b2", t: qsTr("오른쪽 버튼"), side: 1, top: 0.16 }, { k: "dpi", t: page.cur.ratbag ? qsTr("감도 단계 · %1 DPI").arg(hub.fmtNum(page.cur.ratbag.dpis[page.cur.ratbag.active] || 0)) : qsTr("감도 버튼"), side: 1, top: 0.42 } ]
                : stage.kindKey === "kbd" ? [
                { k: "hz", t: qsTr("보고 속도 · %1 Hz").arg(hub.fmtNum(page.cur.pollHz || 0)), side: 0, top: 0.2 },
                { k: "sp", t: page.cur.repeat ? qsTr("반복 지연 · %1 ms").arg(page.cur.repeat.delay) : qsTr("스페이스"), side: 0, top: 0.78 },
                { k: "fn", t: page.cur.conn, side: 1, top: 0.78 } ]
                : [ { k: "band", t: qsTr("헤드밴드"), side: 1, top: 0.12 }, { k: "cup", t: qsTr("이어컵"), side: 1, top: 0.4 },
                    { k: "bat", t: page.cur.battery ? qsTr("배터리 %1%").arg(page.cur.battery.level) : qsTr("배터리"), side: 0, top: 0.36 },
                    { k: "mic", t: qsTr("마이크"), side: 0, top: 0.66 } ]
            Canvas {
                id: lines; anchors.fill: parent; renderStrategy: Canvas.Cooperative
                onWidthChanged: requestPaint(); onHeightChanged: requestPaint()
                Connections { target: stage; function onAnChanged() { lines.requestPaint() } function onCallsChanged() { lines.requestPaint() } }
                Connections { target: devImg; function onPaintedWidthChanged() { lines.requestPaint() } function onStatusChanged() { lines.requestPaint() } }
                onPaint: {
                    var c = getContext("2d"); c.reset()
                    if (!stage.an || devImg.status !== Image.Ready) return
                    c.lineWidth = 1; c.strokeStyle = "rgba(124,170,255,0.6)"; c.fillStyle = "#7d93ff"
                    for (var i = 0; i < labs.count; i++) {
                        var L = labs.itemAt(i), a = stage.an.anchors[stage.calls[i].k]
                        if (!L || !a) continue
                        var x = stage.pox + a[0] * stage.pw, y = stage.poy + a[1] * stage.ph
                        var lx = stage.calls[i].side === 0 ? L.x + L.width + 4 : L.x - 4, ly = L.y + L.height / 2
                        var kx = stage.calls[i].side === 0 ? Math.min(x - 24, lx + 40) : Math.max(x + 24, lx - 40)
                        c.beginPath(); c.moveTo(lx, ly); c.lineTo(kx, ly); c.lineTo(x, y); c.stroke()
                        c.beginPath(); c.arc(x, y, 3.2, 0, 2 * Math.PI); c.fill()
                    }
                }
            }
            Repeater {
                id: labs
                model: stage.an && devImg.status === Image.Ready ? stage.calls : []
                Rectangle {
                    x: modelData.side === 0 ? 14 : stage.width - width - 14
                    y: stage.height * modelData.top
                    width: lt.implicitWidth + 18; height: 26; radius: 13
                    color: Qt.rgba(0.05, 0.08, 0.18, Theme.dark ? 0.78 : 0.7); border.width: 1; border.color: Qt.rgba(0.49, 0.58, 1, 0.4)
                    onXChanged: lines.requestPaint(); onYChanged: lines.requestPaint()
                    Text { id: lt; anchors.centerIn: parent; text: modelData.t; color: "#dfe6ff"; font.pixelSize: 12; font.family: Theme.font }
                }
            }
            Row {
                anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 12; spacing: 6
                SButton { visible: !!stage.photo; implicitHeight: 28; radius: 14; text: qsTr("기본 그림"); onClicked: { var p = Object.assign({}, page.photos); delete p[page.cur.id]; page.photos = p; sys.writeFile(page.photoCfg, JSON.stringify(p)) } }
                SButton { implicitHeight: 28; radius: 14; icon: "insert-image"; text: qsTr("내 사진 넣기"); enabled: !!page.cur; onClicked: photoDlg.open() }
            }
            Rectangle {
                visible: !!page.cur && (page.cur.kind === "mouse" && !!page.cur.ratbag)
                anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 12
                width: bt.implicitWidth + 22; height: 26; radius: 13; color: Qt.rgba(0.05, 0.08, 0.18, 0.8); border.width: 1; border.color: Theme.accent
                Text { id: bt; anchors.centerIn: parent; color: "white"; font.pixelSize: 12; font.weight: Font.DemiBold; font.family: Theme.font
                       text: page.cur && page.cur.ratbag ? hub.fmtNum(page.cur.ratbag.dpis[page.cur.ratbag.active] || 0) + " DPI" : "" }
            }
        }
        FileDialog {
            id: photoDlg
            title: qsTr("기기 사진 고르기")
            nameFilters: [qsTr("그림 (*.jpg *.jpeg *.png *.webp)")]
            onAccepted: {
                var p = Object.assign({}, page.photos); p[page.cur.id] = page.localPath(selectedFile); page.photos = p
                sys.writeFile(page.photoCfg, JSON.stringify(p))
            }
        }
        // facts
        Rectangle {
            y: stage.height + 14; width: parent.width; height: parent.height - y
            radius: Theme.rLg; color: Theme.card; border.width: 1; border.color: Theme.rim
            visible: !!page.cur
            Flickable {
                anchors.fill: parent; anchors.margins: 18; clip: true; contentHeight: facts.implicitHeight; boundsBehavior: Flickable.StopAtBounds
                Column {
                    id: facts; width: parent.width; spacing: 6
                    SText { text: page.cur ? (page.cur.vendor ? page.cur.vendor + " " : "") + page.cur.name : ""; font.pixelSize: 17; font.weight: Font.DemiBold; width: parent.width }
                    SText { role: "sub"; text: page.cur ? page.kindName(page.cur.kind) + " · " + page.cur.conn : "" }
                    Item { width: 1; height: 6 }
                    Grid {
                        columns: 2; columnSpacing: 24; rowSpacing: 10; width: parent.width
                        Fact { k: qsTr("보고 속도 (장치 설정)"); v: page.cur && page.cur.pollHz ? hub.fmtNum(page.cur.pollHz) + " Hz" : "-" }
                        Fact { k: qsTr("직접 잰 값"); v: page.cur && page.measured[page.cur.id] ? (page.measured[page.cur.id].hz ? hub.fmtNum(page.measured[page.cur.id].hz) + " Hz" : qsTr("움직임 없음")) : "-" }
                        Fact { k: qsTr("감도"); v: page.cur && page.cur.ratbag ? hub.fmtNum(page.cur.ratbag.dpis[page.cur.ratbag.active] || 0) + " DPI" : page.cur && page.cur.kind === "mouse" ? qsTr("마우스 버튼으로 정함") : "-" }
                        Fact { k: qsTr("배터리"); v: page.cur && page.cur.battery ? page.cur.battery.level + "%" + (page.cur.battery.charging ? qsTr(" · 충전 중") : "") : page.cur && page.cur.conn === "USB" ? qsTr("유선") : "-" }
                    }
                    Item { width: 1; height: 4 }
                    Rectangle { width: parent.width; height: 1; color: Theme.divider }
                    SText { width: parent.width; role: "muted"; font.pixelSize: 11; wrapMode: Text.Wrap; elide: Text.ElideNone; topPadding: 4
                            text: !page.cur ? "" : page.cur.kind === "mouse" ? (page.cur.ratbag ? qsTr("이 마우스는 libratbag으로 DPI와 보고 속도를 마우스 안에 바로 저장해요.") : qsTr("이 마우스의 DPI·보고 속도는 리눅스 드라이버(libratbag)가 아직 지원하지 않아요. 마우스 버튼으로 바꾼 값을 그대로 써요. 포인터 속도와 가속 끄기는 여기서 바꿀 수 있어요."))
                                  : page.cur.kind === "head" ? qsTr("HeadsetControl이 이 헤드셋의 기능을 읽어요. 지원하는 기능만 보여요.")
                                  : qsTr("키 반복은 모든 키보드에 적용돼요. 조명·키 매핑은 제조사 웹 설정(WebHID)에서 바꿀 수 있어요.") }
                    SText { width: parent.width; role: "muted"; font.pixelSize: 11; text: page.cur && page.cur.vid ? "USB " + page.cur.vid + ":" + page.cur.pid + "  ·  " + (page.cur.events || []).join(", ") : "" }
                }
            }
        }
    }

    // ---- right: settings ----
    Rectangle {
        id: panel
        x: left.x + left.width + 18; y: left.y
        width: page.width - x - 28; height: left.height
        radius: Theme.rLg; color: Theme.card; border.width: 1; border.color: Theme.rim
        visible: !!page.cur
        Row {
            id: tabs
            x: 0; y: 0; width: parent.width; height: 48
            Repeater {
                model: [{ id: "perf", t: qsTr("성능") }, { id: "info", t: qsTr("장치 정보") }]
                Item {
                    width: tabs.width / 2; height: 48
                    SText { anchors.centerIn: parent; text: modelData.t; font.pixelSize: 13; font.weight: page.tab === modelData.id ? Font.DemiBold : Font.Normal; color: page.tab === modelData.id ? Theme.text1 : Theme.text2 }
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: page.tab === modelData.id ? 2 : 1; color: page.tab === modelData.id ? Theme.accent : Theme.divider }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.tab = modelData.id }
                }
            }
        }
        Flickable {
            x: 22; y: 62; width: parent.width - 44; height: parent.height - y - 14
            clip: true; contentHeight: setCol.implicitHeight + 20; boundsBehavior: Flickable.StopAtBounds
            C.ScrollBar.vertical: C.ScrollBar { contentItem: Rectangle { implicitWidth: 4; radius: 2; color: Qt.rgba(0.5, 0.5, 0.5, 0.4) } }
            Column {
                id: setCol; width: parent.width - 14; spacing: 4
                readonly property var d: page.cur
                readonly property var rb: d && d.ratbag ? d.ratbag : null

                // ======== mouse ========
                Setting {
                    visible: page.tab === "perf" && !!setCol.rb && setCol.rb.rates.length > 0
                    title: qsTr("보고 속도"); sub: qsTr("초당 보고 횟수. 높을수록 반응이 빠르고 CPU를 조금 더 써요. 8000 Hz는 메인보드 뒤쪽 USB 포트에 꽂을 때 가장 안정적이에요.")
                    Flow {
                        width: parent.width; spacing: 4
                        Repeater {
                            model: setCol.rb ? setCol.rb.rates : []
                            Seg { t: modelData >= 1000 ? (modelData / 1000) + "K" : modelData; on: setCol.rb && setCol.rb.rate === modelData
                                  onPick: { var rb = Object.assign({}, setCol.rb, { rate: modelData }); page.setDev({ ratbag: rb })
                                            hub.call("devback.ratbag_set", [rb.key, "rate", modelData], function(r) { page.done(r, qsTr("보고 속도를")) }) } }
                        }
                    }
                }
                Setting {
                    visible: page.tab === "perf" && !!setCol.rb && setCol.rb.dpiList.length > 1
                    title: qsTr("감도 (DPI)"); sub: qsTr("지금 쓰는 단계의 감도예요. 숫자를 넣거나 밀어서 정해요.")
                    readonly property int lo: setCol.rb && setCol.rb.dpiList.length ? setCol.rb.dpiList[0] : 100
                    readonly property int hi: setCol.rb && setCol.rb.dpiList.length ? setCol.rb.dpiList[setCol.rb.dpiList.length - 1] : 26000
                    readonly property int curDpi: setCol.rb ? (setCol.rb.dpis[setCol.rb.active] || lo) : lo
                    function nearest(v) { var l = setCol.rb.dpiList, b = l[0]; for (var i = 0; i < l.length; i++) if (Math.abs(l[i] - v) < Math.abs(b - v)) b = l[i]; return b }
                    function apply(v) {
                        v = nearest(v); var rb = Object.assign({}, setCol.rb); var ds = rb.dpis.slice(); ds[rb.active] = v; rb.dpis = ds; page.setDev({ ratbag: rb })
                        hub.call("devback.ratbag_set", [rb.key, "dpi", v], function(r) { page.done(r, qsTr("감도를")) })
                    }
                    id: dpiSet
                    Row {
                        width: parent.width; spacing: 12
                        SSlider { width: parent.width - 150; anchors.verticalCenter: parent.verticalCenter; from: dpiSet.lo; to: dpiSet.hi; stepSize: 50; value: dpiSet.curDpi; live: false
                                  onCommitted: (v) => dpiSet.apply(v) }
                        SField { width: 84; search: false; text: String(dpiSet.curDpi); onAccepted: { var v = parseInt(text); if (v > 0) dpiSet.apply(v) } }
                        SText { text: "DPI"; role: "sub"; anchors.verticalCenter: parent.verticalCenter }
                    }
                }
                Setting {
                    visible: page.tab === "perf" && !!setCol.rb && setCol.rb.dpis.length > 1
                    title: qsTr("감도 단계"); sub: qsTr("마우스의 감도 버튼을 누를 때마다 넘어가는 단계예요. 지금 단계는 파란색이에요.")
                    Flow {
                        width: parent.width; spacing: 6
                        Repeater {
                            model: setCol.rb ? setCol.rb.dpis : []
                            Seg { t: hub.fmtNum(modelData); on: setCol.rb && setCol.rb.active === index; w: 70 }
                        }
                    }
                }
                Setting {
                    visible: page.tab === "perf" && !!setCol.d && (setCol.d.kind === "mouse" || setCol.d.kind === "touchpad") && !!setCol.d.pointer
                    title: qsTr("포인터 가속 끄기 (flat)"); sub: qsTr("마우스를 움직인 만큼만 커서가 움직여요. 게임에 좋아요.")
                    trailing: SToggle { showLabel: false; checked: !!(setCol.d && setCol.d.pointer && setCol.d.pointer.flat)
                        onToggled: (on) => { page.setDev({ pointer: Object.assign({}, setCol.d.pointer, { flat: on }) })
                                             hub.call("devback.pointer_set", [setCol.d.mouseEv, null, on], function(r) { page.done(r, qsTr("가속 설정을")) }) } }
                }
                Setting {
                    visible: page.tab === "perf" && !!setCol.d && !!setCol.d.pointer
                    title: qsTr("포인터 속도"); sub: qsTr("가운데가 기본이에요. DPI는 그대로 두고 화면 속 커서만 빨라지거나 느려져요.")
                    Row { width: parent.width; spacing: 12
                        SSlider { id: spd; width: parent.width - 60; from: -1; to: 1; stepSize: 0.05; value: setCol.d && setCol.d.pointer ? setCol.d.pointer.speed : 0; live: false
                                  onCommitted: (v) => { page.setDev({ pointer: Object.assign({}, setCol.d.pointer, { speed: v }) })
                                                        hub.call("devback.pointer_set", [setCol.d.mouseEv, v, null], function(r) { page.done(r, qsTr("포인터 속도를")) }) } }
                        SText { text: (spd.shown >= 0 ? "+" : "") + spd.shown.toFixed(2); anchors.verticalCenter: parent.verticalCenter; font.weight: Font.DemiBold } }
                }
                Setting {
                    visible: page.tab === "perf" && !!setCol.d && setCol.d.kind === "mouse" && !!setCol.d.mouseEv
                    title: qsTr("보고 속도 직접 재기"); sub: qsTr("버튼을 누르고 4초 동안 마우스를 크게 계속 움직이세요. 실제로 들어오는 보고 간격을 재요.")
                    Row { spacing: 12
                        SButton { kind: "accent"; implicitHeight: 34; radius: 17; icon: "media-playback-start"; text: page.measuring ? qsTr("움직이세요…") : qsTr("재기"); busy: page.measuring
                            onClicked: { if (page.measuring) return; page.measuring = true; var id = setCol.d.id
                                hub.call("devback.measure", [setCol.d.mouseEv, 4], function(r) {
                                    page.measuring = false
                                    if (r && r.error === "permission") { toast.show(qsTr("입력 장치를 읽을 권한이 없어요 (input 그룹)"), "g:cross"); return }
                                    var m = Object.assign({}, page.measured); m[id] = r || {}; page.measured = m }) } }
                        SText { anchors.verticalCenter: parent.verticalCenter; font.pixelSize: 15; font.weight: Font.DemiBold
                                text: setCol.d && page.measured[setCol.d.id] ? (page.measured[setCol.d.id].hz ? qsTr("%1 Hz · 최고 %2 Hz").arg(hub.fmtNum(page.measured[setCol.d.id].hz)).arg(hub.fmtNum(page.measured[setCol.d.id].best || 0)) : qsTr("움직임을 못 받았어요")) : "" } }
                }
                Setting {
                    visible: page.tab === "perf" && !!setCol.d && setCol.d.kind === "mouse" && !setCol.rb
                    title: qsTr("DPI·보고 속도"); sub: qsTr("libratbag이 이 마우스를 아직 몰라요. 제조사 프로그램이나 마우스 버튼으로 정한 값이 그대로 쓰여요.")
                }

                // ======== keyboard ========
                Setting {
                    visible: page.tab === "perf" && !!setCol.d && setCol.d.kind === "kbd" && !!setCol.d.repeat
                    title: qsTr("키 반복 지연"); sub: qsTr("키를 누르고 있을 때 반복이 시작되기까지 기다리는 시간이에요.")
                    Row { width: parent.width; spacing: 12
                        SSlider { id: rdel; width: parent.width - 80; from: 150; to: 1000; stepSize: 10; value: setCol.d && setCol.d.repeat ? setCol.d.repeat.delay : 600; live: false
                                  onCommitted: (v) => { var rp = { delay: Math.round(v), rate: setCol.d.repeat.rate }; page.setDev({ repeat: rp })
                                                        hub.call("devback.repeat_set", [rp.delay, rp.rate], function(r) { page.done(r, qsTr("반복 지연을")) }) } }
                        SText { text: Math.round(rdel.shown) + " ms"; anchors.verticalCenter: parent.verticalCenter; font.weight: Font.DemiBold } }
                }
                Setting {
                    visible: page.tab === "perf" && !!setCol.d && setCol.d.kind === "kbd" && !!setCol.d.repeat
                    title: qsTr("키 반복 속도"); sub: qsTr("반복이 시작된 뒤 1초에 몇 번 입력할지예요.")
                    Row { width: parent.width; spacing: 12
                        SSlider { id: rrate; width: parent.width - 80; from: 5; to: 60; stepSize: 1; value: setCol.d && setCol.d.repeat ? setCol.d.repeat.rate : 25; live: false
                                  onCommitted: (v) => { var rp = { delay: setCol.d.repeat.delay, rate: Math.round(v) }; page.setDev({ repeat: rp })
                                                        hub.call("devback.repeat_set", [rp.delay, rp.rate], function(r) { page.done(r, qsTr("반복 속도를")) }) } }
                        SText { text: qsTr("%1회/초").arg(Math.round(rrate.shown)); anchors.verticalCenter: parent.verticalCenter; font.weight: Font.DemiBold } }
                }
                Setting {
                    visible: page.tab === "perf" && !!setCol.d && setCol.d.kind === "kbd"
                    title: qsTr("여기서 눌러 보기"); sub: qsTr("바꾼 반복 설정을 바로 시험해요.")
                    SField { width: parent.width; search: false; placeholder: qsTr("키를 누르고 있어 보세요") }
                }

                // ======== headset ========
                Setting {
                    readonly property bool has: !!setCol.d && setCol.d.kind === "head" && (setCol.d.caps || []).indexOf("CAP_SIDETONE") >= 0
                    visible: page.tab === "perf" && has
                    title: qsTr("내 목소리 듣기 (사이드톤)"); sub: qsTr("말할 때 내 목소리를 헤드셋으로 같이 들려줘요. 0이면 꺼져요.")
                    Row { width: parent.width; spacing: 12
                        SSlider { id: side; width: parent.width - 60; from: 0; to: 128; stepSize: 1; value: 0; live: false
                                  onCommitted: (v) => hub.call("devback.headset_set", [setCol.d.idx, "sidetone", Math.round(v)], function(r) { page.done(r, qsTr("사이드톤을")) }) }
                        SText { text: Math.round(side.shown); anchors.verticalCenter: parent.verticalCenter; font.weight: Font.DemiBold } }
                }
                Setting {
                    visible: page.tab === "perf" && !!setCol.d && setCol.d.kind === "head" && (setCol.d.caps || []).indexOf("CAP_LIGHTS") >= 0
                    title: qsTr("조명"); sub: qsTr("헤드셋의 불빛을 켜고 꺼요.")
                    trailing: SToggle { showLabel: false; checked: true; onToggled: (on) => hub.call("devback.headset_set", [setCol.d.idx, "lights", on ? 1 : 0], function(r) { page.done(r, qsTr("조명을")) }) }
                }
                Setting {
                    visible: page.tab === "perf" && !!setCol.d && setCol.d.kind === "head" && (setCol.d.caps || []).indexOf("CAP_INACTIVE_TIME") >= 0
                    title: qsTr("자동 꺼짐"); sub: qsTr("소리가 없을 때 이 시간이 지나면 꺼져요. 0이면 꺼지지 않아요.")
                    Row { width: parent.width; spacing: 12
                        SSlider { id: inact; width: parent.width - 60; from: 0; to: 90; stepSize: 5; value: 30; live: false
                                  onCommitted: (v) => hub.call("devback.headset_set", [setCol.d.idx, "inactive", Math.round(v)], function(r) { page.done(r, qsTr("자동 꺼짐을")) }) }
                        SText { text: qsTr("%1분").arg(Math.round(inact.shown)); anchors.verticalCenter: parent.verticalCenter; font.weight: Font.DemiBold } }
                }
                Setting {
                    visible: page.tab === "perf" && !!setCol.d && setCol.d.kind === "head" && (setCol.d.caps || []).indexOf("CAP_EQUALIZER_PRESET") >= 0 && (setCol.d.eqPresets || 0) > 0
                    title: qsTr("이퀄라이저"); sub: qsTr("헤드셋에 들어 있는 소리 프리셋이에요.")
                    Flow { width: parent.width; spacing: 4
                        Repeater { model: setCol.d && setCol.d.eqPresets ? setCol.d.eqPresets : 0
                            Seg { t: qsTr("프리셋 %1").arg(index + 1); w: 84; onPick: hub.call("devback.headset_set", [setCol.d.idx, "eq", index], function(r) { page.done(r, qsTr("이퀄라이저를")) }) } } }
                }
                Setting {
                    visible: page.tab === "perf" && !!setCol.d && setCol.d.kind === "head" && !(setCol.d.caps || []).length
                    title: qsTr("헤드셋 기능"); sub: qsTr("이 헤드셋은 HeadsetControl이 지원하지 않아요. 소리와 마이크는 그대로 쓸 수 있어요.")
                }

                // ======== info ========
                Repeater {
                    model: page.tab === "info" && setCol.d ? [
                        [qsTr("이름"), (setCol.d.vendor ? setCol.d.vendor + " " : "") + setCol.d.name], [qsTr("종류"), page.kindName(setCol.d.kind)],
                        [qsTr("연결"), setCol.d.conn], [qsTr("보고 속도 (장치 설정)"), setCol.d.pollHz ? hub.fmtNum(setCol.d.pollHz) + " Hz" : "-"],
                        [qsTr("배터리"), setCol.d.battery ? setCol.d.battery.level + "%" : "-"], ["USB ID", setCol.d.vid ? setCol.d.vid + ":" + setCol.d.pid : "-"],
                        [qsTr("입력 장치"), (setCol.d.events || []).join(", ") || "-"],
                        [qsTr("설정 지원"), setCol.d.kind === "mouse" ? (setCol.d.ratbag ? "libratbag ✓" : qsTr("libratbag 미지원")) + (setCol.d.pointer ? " · KWin ✓" : "")
                                       : setCol.d.kind === "head" ? ((setCol.d.caps || []).length ? "HeadsetControl ✓" : qsTr("HeadsetControl 미지원")) : "KWin ✓"]
                    ] : []
                    Item { width: setCol.width; height: 40
                        SText { text: modelData[0]; role: "sub"; anchors.verticalCenter: parent.verticalCenter }
                        SText { x: 170; width: parent.width - 170; text: modelData[1]; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter }
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.divider } }
                }
            }
        }
    }

    // ---- parts ----
    component Setting: Item {
        id: st
        property string title
        property string sub
        property Item trailing: null
        default property alias body: bodyCol.data
        width: parent ? parent.width : 0
        height: visible ? Math.max(head.implicitHeight, trailingBox.height) + (bodyCol.children.length ? bodyCol.implicitHeight + 12 : 0) + 30 : 0
        onTrailingChanged: if (trailing) trailing.parent = trailingBox
        Column { id: head; width: parent.width - (st.trailing ? 70 : 0); y: 14; spacing: 3
            SText { text: st.title; font.pixelSize: 14; font.weight: Font.DemiBold; width: parent.width }
            SText { text: st.sub; role: "sub"; width: parent.width; wrapMode: Text.Wrap; elide: Text.ElideNone; lineHeight: 1.2 } }
        Item { id: trailingBox; anchors.right: parent.right; y: 18; width: st.trailing ? st.trailing.width : 0; height: st.trailing ? st.trailing.height : 0 }
        Column { id: bodyCol; y: head.y + head.implicitHeight + 12; width: parent.width; spacing: 6 }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.divider }
    }
    component Seg: Rectangle {
        id: sg
        property string t
        property bool on: false
        property int w: 52
        signal pick()
        width: Math.max(w, sgt.implicitWidth + 20); height: 32; radius: 8
        color: on ? Theme.accent : sgma.containsMouse ? Theme.hoverStrong : Theme.hover
        border.width: 1; border.color: on ? Theme.accent : Theme.rim
        SText { id: sgt; anchors.centerIn: parent; text: sg.t; font.pixelSize: 12; font.weight: sg.on ? Font.DemiBold : Font.Normal; color: sg.on ? Theme.textOnAccent : Theme.text1 }
        MouseArea { id: sgma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sg.pick() }
    }
    component Fact: Column {
        property string k
        property string v
        width: (facts.width - 24) / 2; spacing: 1
        SText { text: parent.k; role: "sub"; width: parent.width }
        SText { text: parent.v; font.pixelSize: 17; font.weight: Font.DemiBold; width: parent.width }
    }
}
