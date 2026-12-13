// 하는 일: Roblox 설정 페이지예요 — Roblox 자체 설정 파일(GlobalBasicSettings_13.xml)의 FPS 제한 등을 바꿔요.
// 부르는 곳: main.qml 의 페이지 Loader(files.roblox). dsback.gbs_status / gbs_set / gbs_restore 를 써요.
import QtQuick
import QtQuick.Layouts
import DelayUI
import DelaySys

// Roblox 설정: Roblox's own settings file GlobalBasicSettings_13.xml (frame rate cap, graphics level, volume, mouse ...).
// Sober keeps it in ~/.var/app/org.vinegarhq.Sober/data/sober/appData/. dsback edits one value in place (the rest of the
// file stays byte for byte), with a backup, and refuses while Roblox runs (it would write its own copy back on exit).
Page {
    id: pg
    icon: "g:sun"
    title: qsTr("Roblox 설정")
    subtitle: qsTr("프레임 제한 해제와 Roblox 설정 파일(GlobalBasicSettings_13.xml)을 직접 바꿉니다. Roblox를 끈 상태에서 바꾸세요.")
    property var st: ({ exists: false, items: [], items0: 0 })
    readonly property var items: st.items || []
    function item(n) { for (var i = 0; i < items.length; i++) if (items[i].name === n) return items[i]; return null }
    readonly property var fps: item("FramerateCap")

    function reload() { app.call("dsback.gbs_status", [], function(r) { if (r) pg.st = r }) }
    function save(name, value) {
        app.call("dsback.gbs_set", [name, value], function(r) {
            if (r && r.ok) { toast.show(qsTr("저장했습니다"), "g:check"); pg.reload() }
            else { toast.show((r && r.error) || qsTr("저장하지 못했습니다"), "g:cross"); pg.reload() }
        })
    }
    Component.onCompleted: reload()

    Rectangle {
        visible: !pg.st.exists
        Layout.fillWidth: true; Layout.preferredHeight: missT.implicitHeight + 24; radius: Theme.rSm
        color: Qt.rgba(1, 0.75, 0.2, 0.12); border.width: 1; border.color: Qt.rgba(1, 0.75, 0.2, 0.4)
        SText { id: missT; x: 14; y: 12; width: parent.width - 28; wrapMode: Text.Wrap
                text: qsTr("Roblox 설정 파일이 아직 없습니다. 게임을 한 번 실행해서 들어갔다가 끝낸 뒤 이 화면을 다시 여세요. (파일이 없을 때 Sober가 멈추므로 DelayStrap은 이 파일을 대신 만들지 않습니다.)") }
    }
    Rectangle {
        visible: pg.st.exists && !!pg.st.running
        Layout.fillWidth: true; Layout.preferredHeight: runT.implicitHeight + 24; radius: Theme.rSm
        color: Qt.rgba(1, 0.42, 0.42, 0.12); border.width: 1; border.color: Qt.rgba(1, 0.42, 0.42, 0.4)
        SText { id: runT; x: 14; y: 12; width: parent.width - 28; wrapMode: Text.Wrap
                text: qsTr("Roblox가 실행 중입니다. 지금 바꾸면 Roblox가 끝날 때 원래 값으로 덮어씁니다. 게임을 끝낸 뒤 바꾸세요.") }
    }

    SHeader { text: qsTr("프레임 속도") }
    SRow {
        icon: "g:sun"; title: qsTr("최대 프레임 속도 (FPS 제한)"); enabled: pg.st.exists && !!pg.fps
        subtitle: pg.fps ? qsTr("지금: ") + (parseInt(pg.fps.value) <= 0 ? qsTr("제한 없음") : pg.fps.value + " FPS") + qsTr(". 원하는 숫자를 직접 넣거나 아래 버튼을 쓰세요. 모니터 주사율보다 높으면 화면이 찢어질 수 있습니다.") : qsTr("파일에 FramerateCap이 없습니다")
        RowLayout {
            spacing: 8
            SField { id: fpsField; search: false; implicitWidth: 90; placeholder: "FPS"; text: pg.fps ? String(pg.fps.value) : ""
                     onEditingFinished: if (pg.fps && text !== String(pg.fps.value)) pg.save("FramerateCap", text) }
        }
    }
    RowLayout {
        Layout.fillWidth: true; spacing: 8; enabled: pg.st.exists && !!pg.fps
        Repeater {
            model: [{ t: "30", v: 30 }, { t: "60", v: 60 }, { t: "120", v: 120 }, { t: "144", v: 144 }, { t: "165", v: 165 }, { t: "240", v: 240 }, { t: qsTr("제한 해제"), v: 0 }]
            SButton { text: modelData.t; onClicked: pg.save("FramerateCap", modelData.v) }
        }
    }
    SText { role: "sub"; Layout.fillWidth: true; wrapMode: Text.Wrap
            text: qsTr("FPS 해제용 FastFlag(DFIntTaskSchedulerTargetFps)는 Roblox가 2025년 9월부터 막아서 동작하지 않습니다. 이 설정 파일의 값은 Roblox가 읽습니다. 수직 동기화는 DelayStrap › 실행 옵션에서 끕니다.") }

    SHeader { text: qsTr("자주 쓰는 설정"); visible: pg.st.exists }
    Repeater {
        model: pg.st.exists ? ["GraphicsQualityLevel", "MasterVolume", "MouseSensitivity"] : []
        SRow {
            visible: pg.item(modelData) !== null
            icon: "g:monitor"; title: modelData
            subtitle: pg.item(modelData) ? pg.item(modelData).hint : ""
            SField { search: false; implicitWidth: 90; text: pg.item(modelData) ? String(pg.item(modelData).value) : ""
                     onEditingFinished: if (pg.item(modelData) && text !== String(pg.item(modelData).value)) pg.save(modelData, text) }
        }
    }

    SHeader { text: qsTr("모든 설정 (고급)"); visible: pg.st.exists }
    SField { id: q; visible: pg.st.exists; Layout.fillWidth: true; placeholder: qsTr("설정 이름 검색") }
    // 파일에 있는 설정이 모두 한 줄씩 만들어져요. 검색 글자마다, 저장할 때마다 전부 새로 만드는 곳이라 느려질 수 있어요
    Repeater {
        model: !pg.st.exists ? [] : (q.text ? pg.items.filter(function(x) { return x.name.toLowerCase().indexOf(q.text.toLowerCase()) >= 0 }) : pg.items)
        SRow {
            icon: modelData.known ? "g:check" : "g:terminal"
            title: modelData.name
            subtitle: modelData.type + (modelData.hint ? " · " + modelData.hint : "")
            RowLayout {
                spacing: 8
                SToggle { visible: modelData.type === "bool"; checked: modelData.value === "true"; onToggled: function(on) { pg.save(modelData.name, on ? "true" : "false") } }
                SField { visible: modelData.type !== "bool"; search: false; implicitWidth: 130; text: modelData.value
                         onEditingFinished: if (text !== modelData.value) pg.save(modelData.name, text) }
            }
        }
    }

    SHeader { text: qsTr("파일"); visible: pg.st.exists }
    SRow { visible: pg.st.exists; icon: "g:swap"; title: qsTr("백업에서 되돌리기"); subtitle: qsTr("마지막으로 바꾸기 전 파일로 돌아갑니다 (원본은 .delayos-orig로 따로 보관)")
        SButton { text: qsTr("되돌리기"); onClicked: app.call("dsback.gbs_restore", [], function(r) { toast.show(r && r.ok ? qsTr("되돌렸습니다") : ((r && r.error) || qsTr("완료하지 못했습니다")), r && r.ok ? "g:check" : "g:cross"); pg.reload() }) } }
    SRow { icon: "g:hdd"; title: qsTr("파일 위치"); subtitle: pg.st.path || ""
        SButton { text: qsTr("폴더 열기"); onClicked: sys.openUrl("file://" + String(pg.st.path || "").replace(/\/[^\/]*$/, "")) } }
}
