// Measured disk use of the two installation choices (installer page "DelayOS를 얼마나 설치할까요?").
// "df" of / after the first boot of a test installation of each choice (docs/install-edition.md,
// "Measured"); GiB, rounded. Update both numbers when the image changes much (packages-medium.x86_64,
// profile/packages.x86_64, usr/share/delayos/minimal-remove.list).
import QtQuick

QtObject {
    readonly property real fullGb: 8.5
    readonly property real minimalGb: 6.5
    readonly property string measuredOn: "2026-11-30"
}
