// Measured disk use of the two installation choices (installer page "DelayOS를 얼마나 설치할까요?").
// "df" of / after the first boot of a test installation of each choice (docs/ko/install-edition.md,
// "Measured"); GiB, rounded. Update both numbers when the image changes much (packages-medium.x86_64,
// profile/packages.x86_64, usr/share/delayos/minimal-remove.list).
import QtQuick

QtObject {
    // btrfs (the default): transparent compression (zstd:1)
    readonly property real fullGb: 8.5
    readonly property real minimalGb: 6.5
    // ext4 / xfs: no compression, the same files take about half as much again
    readonly property real fullPlainGb: 13.5
    readonly property real minimalPlainGb: 9.8
    readonly property string measuredOn: "2026-11-30"
}
