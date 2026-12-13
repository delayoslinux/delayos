// 하는 일: 색 프로필 페이지예요. 모니터마다 색 보정 파일(ICC)을 고르거나, 모니터 기본(EDID) 또는 사용 안 함으로 정해요.
// (12-11: KDE의 kcm_kscreen 창 대신. HDR과 넓은 색 영역은 디스플레이 페이지에 있어요)
// 부르는 곳: 디스플레이 페이지의 "색 프로필" (registry.js의 colorprofile).
import QtQuick
import QtQuick.Layouts
import QtCore
import DelayUI
import DelaySys
import "../components"
import "../controls"

SPage {
    id: pg
    property var outs: []
    property var profiles: []
    property bool loaded: false
    property int sel: 0
    readonly property var o: outs.length > sel ? outs[sel] : null
    readonly property var srcs: ["sRGB", "EDID", "ICC"]
    function load(done) {
        win.call("sb.iccprof.outputs", [], function(r) {
            if (r && r.outputs) { pg.outs = r.outputs; pg.profiles = r.profiles || []; pg.loaded = true }
            if (pg.sel >= pg.outs.length) pg.sel = 0
            if (done) done()
        })
    }
    function refresh() { load() }
    function failText(r) {
        if (r && r.error === "notIcc") return qsTr("ICC 색 프로필 파일이 아닙니다")
        if (r && r.error === "unsupported") return qsTr("이 Plasma 버전에서는 이 설정을 쓸 수 없습니다")
        return qsTr("색 프로필을 바꾸지 못했습니다")
    }
    // after a change the outputs are read again; a refused one goes back (sync) with a toast
    function apply(dd, fn, args) {
        win.call(fn, args, function(r) {
            pg.load(function() {
                if (dd) dd.sync()
                if (!r || r.ok !== true) win.toast(pg.failText(r), "g:cross")
            })
        })
    }
    function useFile(dd, path) { if (pg.o) pg.apply(dd, "sb.iccprof.set_profile", [pg.o.name, path]) }

    // the portal file dialog is loaded at the first use, not with the page
    Loader {
        id: picker; active: false
        property Item dd: null
        function open(d) { dd = d; active = true; item.open() }
        sourceComponent: Component {
            FileDialogShim {
                title: qsTr("색 프로필 파일 선택")
                nameFilters: [qsTr("ICC 색 프로필 (*.icc *.icm *.ICC *.ICM)")]
                currentFolder: StandardPaths.writableLocation(StandardPaths.DownloadLocation)
                onPicked: (p) => pg.useFile(picker.dd, p)
                onRejected: if (picker.dd) picker.dd.sync()
            }
        }
    }

    SText { visible: !pg.loaded; text: qsTr("디스플레이 정보를 불러오는 중…"); role: "sub"; Layout.bottomMargin: 4 }
    SRow {
        visible: pg.outs.length > 1
        icon: "g:monitor"; title: qsTr("디스플레이")
        SDropdown {
            implicitWidth: 200
            model: pg.outs.map(function(x, i) { return (i + 1) + ". " + x.label })
            currentIndex: pg.sel
            onActivated: (i) => pg.sel = i
        }
    }
    SRow {
        key: "cp-source"
        enabled: !!pg.o && pg.o.capable
        icon: "g:monitor"; title: qsTr("색 프로필")
        subtitle: !pg.o || pg.o.capable ? qsTr("모니터 색을 정확하게 맞추는 방법") : qsTr("이 디스플레이는 색 프로필을 지원하지 않습니다")
        SDropdown {
            id: srcDd
            implicitWidth: 200
            model: [qsTr("사용 안 함"), qsTr("모니터 기본 (EDID)"), qsTr("ICC 파일")]
            currentIndex: pg.o ? Math.max(0, pg.srcs.indexOf(pg.o.src)) : 0
            onActivated: (i) => {
                // ICC without a file yet: pick one first
                if (pg.srcs[i] === "ICC" && !pg.o.icc) picker.open(srcDd)
                else pg.apply(srcDd, "sb.iccprof.set_source", [pg.o.name, pg.srcs[i]])
            }
        }
    }
    SRow {
        key: "cp-file"
        enabled: !!pg.o && pg.o.capable
        icon: "document-open"; title: qsTr("ICC 프로필 파일")
        subtitle: pg.o && pg.o.icc ? pg.o.iccName + (pg.o.src === "ICC" ? "" : qsTr(" · 사용 중 아님")) : qsTr("고른 파일 없음")
        Row {
            spacing: 8
            SDropdown {
                id: fileDd
                visible: pg.profiles.length > 0
                implicitWidth: 200
                model: pg.profiles.map(function(p) { return p.name })
                currentIndex: pg.o ? pg.profiles.findIndex(function(p) { return p.path === pg.o.icc }) : -1
                displayText: index >= 0 && index < model.length ? model[index] : qsTr("프로필 선택")
                onActivated: (i) => pg.apply(fileDd, "sb.iccprof.set_profile", [pg.o.name, pg.profiles[i].path])
            }
            SButton { text: qsTr("찾아보기"); onClicked: picker.open(null) }
        }
    }
    SText {
        Layout.fillWidth: true; Layout.topMargin: 4; wrapMode: Text.Wrap; role: "sub"
        text: qsTr("고른 파일은 내 폴더의 .local/share/icc 에 복사해 둡니다. 모니터 제조사나 보정 장비가 만든 .icc / .icm 파일을 쓰세요.")
    }
}
