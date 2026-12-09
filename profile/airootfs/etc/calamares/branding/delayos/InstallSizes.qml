// 하는 일: 설치했을 때의 디스크 사용량과 대기 RAM 숫자예요 (지금은 추정값).
// 부르는 곳: summaryq.qml (설치 프로그램의 확인 페이지). 에디션은 2026-12-09부터 하나(Full)예요.
// Disk use and idle RAM of an installation (Ready page summaryq.qml; one edition since 2026-12-09, the Lite numbers
// stay for older installations;
// docs/en/install-edition.md). "df" of / and "free -m" (used, 90 s after the first login) of a test installation;
// GiB / MiB, rounded. Update the numbers when the image changes much (packages-medium.x86_64,
// profile/packages.x86_64, usr/share/delayos/minimal-remove.list).
// SIZE-TODO (size: measure): every number below is an ESTIMATE. Full: measured before the ISO diet, then corrected
// for the kernel headers + compilers for DKMS and the NVIDIA driver; Lite: Full minus the Lite list
// (Proton ~1.2 GB, Steam runtime bits, Waydroid, Podman, KDE extras). idle RAM: 0 = not measured (the page then
// shows no RAM line). Fill all of them from the VM measurements (4 GB and 2 GB VMs, BIOS and UEFI).
import QtQuick

QtObject {
    // btrfs (the default): transparent compression (zstd:1)
    readonly property real fullGb: 8.5          // <!-- size: measure -->
    readonly property real liteGb: 6.0          // <!-- size: measure -->
    // ext4 / xfs: no compression, the same files take about half as much again
    readonly property real fullPlainGb: 13.5    // <!-- size: measure -->
    readonly property real litePlainGb: 9.5     // <!-- size: measure -->
    // idle RAM after login (MiB): TODO measure in the VM
    readonly property int fullIdleMb: 0         // <!-- size: measure -->
    readonly property int liteIdleMb: 0         // <!-- size: measure -->
    readonly property string measuredOn: "estimate"
}
