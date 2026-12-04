// Measured disk use of an installation (shown on the Ready page, summaryq.qml). There are no editions any
// more (docs/install-edition.md): every installation is the same.
// "df" of / after the first boot of a test installation; GiB, rounded. Update the numbers when the image
// changes much (packages-medium.x86_64, profile/packages.x86_64).
// SIZE-TODO: measured before the ISO diet (Chrome, Docker, NVIDIA, linux-lts, LibreOffice, GIMP ... were
// still installed by default): remeasure.
import QtQuick

QtObject {
    // btrfs (the default): transparent compression (zstd:1)
    readonly property real fullGb: 8.5
    // ext4 / xfs: no compression, the same files take about half as much again
    readonly property real fullPlainGb: 13.5
    readonly property string measuredOn: "2026-11-30"
}
