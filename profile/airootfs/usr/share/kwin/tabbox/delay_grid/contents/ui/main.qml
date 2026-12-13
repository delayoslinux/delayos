/*
 DelayOS window switcher: the look of KWin's Thumbnail Grid, built once.

 Thumbnail Grid creates its dialog and every cell again for each Alt+Tab and deletes them when the
 keys are released. Here the dialog and the cells live across shows: a cell belongs to a window, not
 to a row, so the usual Alt+Tab (the same windows in a new order) only moves cells.
 docs/en/latency.md, "Alt+Tab".

 SPDX-FileCopyrightText: 2020 Chris Holland <zrenfire@gmail.com>
 SPDX-FileCopyrightText: 2023 Nate Graham <nate@kde.org>
 SPDX-FileCopyrightText: 2026 DelayOS

 SPDX-License-Identifier: GPL-2.0-or-later
 */

import QtQuick
import QtQuick.Layouts
import QtQml.Models
import org.kde.plasma.core as PlasmaCore
import org.kde.ksvg as KSvg
import org.kde.plasma.components as PlasmaComponents3
import org.kde.kwin as KWin
import org.kde.kirigami as Kirigami

KWin.TabBoxSwitcher {
    id: tabBox

    // KWin resets its model for every show, which would delete and create every cell of a view on it.
    // These objects are the rows of that model (cheap, made again on each reset) ...
    property int rev: 0
    property bool stale: true
    readonly property Instantiator rows: Instantiator {
        model: tabBox.model
        delegate: QtObject {
            readonly property var wid: model.windowId
            readonly property string caption: model.caption
            readonly property var icon: model.icon
            readonly property bool closeable: model.closeable
        }
        onObjectAdded: tabBox.rowsReset()
        onObjectRemoved: tabBox.rowsReset()
    }
    // ... and this is the list the view shows: one entry per window, in the order of the rows.
    readonly property ListModel windows: ListModel {}

    function rowsReset() {
        stale = true;
        if (tabBox.visible) {
            Qt.callLater(tabBox.syncWindows);
        }
    }

    function syncWindows() {
        if (!stale) {
            return;
        }
        stale = false;
        const n = rows.count;
        for (let i = 0; i < n; ++i) {
            const row = rows.objectAt(i);
            const id = row ? String(row.wid) : "";
            if (i < windows.count && windows.get(i).wid === id) {
                continue;
            }
            let j = i + 1;
            while (j < windows.count && windows.get(j).wid !== id) {
                ++j;
            }
            if (j < windows.count) {
                windows.move(j, i, 1);
            } else {
                windows.insert(i, {wid: id});
            }
        }
        if (windows.count > n) {
            windows.remove(n, windows.count - n);
        }
        ++rev;
    }

    PlasmaCore.Dialog {
        location: PlasmaCore.Types.Floating
        visible: tabBox.visible
        flags: Qt.ToolTip | Qt.X11BypassWindowManagerHint
        x: tabBox.screenGeometry.x + tabBox.screenGeometry.width * 0.5 - dialogMainItem.width * 0.5
        y: tabBox.screenGeometry.y + tabBox.screenGeometry.height * 0.5 - dialogMainItem.height * 0.5

        mainItem: FocusScope {
            id: dialogMainItem

            focus: true

            property int maxWidth: tabBox.screenGeometry.width * 0.9
            property int maxHeight: tabBox.screenGeometry.height * 0.7
            property real screenFactor: tabBox.screenGeometry.width / tabBox.screenGeometry.height
            property int maxGridColumnsByWidth: Math.floor(maxWidth / thumbnailGridView.cellWidth)

            property int gridColumns: {         // Simple greedy algorithm
                // respect screenGeometry
                const c = Math.min(thumbnailGridView.count, maxGridColumnsByWidth);
                const residue = thumbnailGridView.count % c;
                if (residue == 0) {
                    return c;
                }
                // start greedy recursion
                return columnCountRecursion(c, c, c - residue);
            }

            property int gridRows: Math.ceil(thumbnailGridView.count / gridColumns)
            property int optimalWidth: thumbnailGridView.cellWidth * gridColumns
            property int optimalHeight: thumbnailGridView.cellHeight * gridRows
            width: Math.min(Math.max(thumbnailGridView.cellWidth, optimalWidth), maxWidth)
            height: Math.min(Math.max(thumbnailGridView.cellHeight, optimalHeight), maxHeight)

            clip: true

            // Step for greedy algorithm
            function columnCountRecursion(prevC, prevBestC, prevDiff) {
                const c = prevC - 1;

                // don't increase vertical extent more than horizontal
                // and don't exceed maxHeight
                if (prevC * prevC <= thumbnailGridView.count + prevDiff ||
                        maxHeight < Math.ceil(thumbnailGridView.count / c) * thumbnailGridView.cellHeight) {
                    return prevBestC;
                }
                const residue = thumbnailGridView.count % c;
                // halts algorithm at some point
                if (residue == 0) {
                    return c;
                }
                // empty slots
                const diff = c - residue;

                // compare it to previous count of empty slots
                if (diff < prevDiff) {
                    return columnCountRecursion(c, c, diff);
                } else if (diff == prevDiff) {
                    // when it's the same try again, we'll stop early enough thanks to the landscape mode condition
                    return columnCountRecursion(c, prevBestC, diff);
                }
                // when we've found a local minimum choose this one (greedy)
                return columnCountRecursion(c, prevBestC, diff);
            }

            // Just to get the margin sizes
            KSvg.FrameSvgItem {
                id: hoverItem
                imagePath: "widgets/viewitem"
                prefix: "hover"
                visible: false
            }

            GridView {
                id: thumbnailGridView
                anchors.fill: parent
                focus: true
                model: tabBox.windows

                // No binding on currentIndex: the view lives across shows and moves its own index when
                // the list changes; KWin's index is taken when it changes and at every show.
                Connections {
                    target: tabBox
                    function onCurrentIndexChanged() {
                        thumbnailGridView.currentIndex = tabBox.currentIndex;
                    }
                    function onAboutToShow() {
                        tabBox.syncWindows();
                        thumbnailGridView.pointerSeen = false;
                        thumbnailGridView.currentIndex = tabBox.currentIndex;
                    }
                }

                // The cell under the pointer, from one handler for the whole view: the cells move while the
                // dialog is hidden, where no hover event reaches them, so a hover state per cell would be
                // stale at the next show. Only a pointer event since this show counts.
                property bool pointerSeen: false
                readonly property int hoveredIndex: pointerSeen && gridHover.hovered
                        ? indexAt(gridHover.point.position.x + contentX, gridHover.point.position.y + contentY) : -1
                HoverHandler {
                    id: gridHover
                    onPointChanged: thumbnailGridView.pointerSeen = true
                }

                readonly property int iconSize: Kirigami.Units.iconSizes.huge
                readonly property int captionRowHeight: Kirigami.Units.gridUnit * 2
                readonly property int columnSpacing: Kirigami.Units.gridUnit
                readonly property int thumbnailWidth: Kirigami.Units.gridUnit * 16
                readonly property int thumbnailHeight: thumbnailWidth * (1.0/dialogMainItem.screenFactor)
                cellWidth: hoverItem.margins.left + thumbnailWidth + hoverItem.margins.right
                cellHeight: hoverItem.margins.top + captionRowHeight + thumbnailHeight + hoverItem.margins.bottom

                keyNavigationWraps: true
                highlightMoveDuration: 0

                delegate: MouseArea {
                    id: thumbnailGridItem
                    width: thumbnailGridView.cellWidth
                    height: thumbnailGridView.cellHeight
                    focus: index === thumbnailGridView.currentIndex

                    // the row of KWin's model for this cell, looked up again after each reset (rev)
                    readonly property QtObject row: (tabBox.rev, tabBox.rows.objectAt(index))
                    readonly property bool wantsClose: row !== null && row.closeable && typeof tabBox.model.close !== 'undefined' &&
                            (index === thumbnailGridView.hoveredIndex
                            || index === thumbnailGridView.currentIndex
                            || Kirigami.Settings.tabletMode
                            || Kirigami.Settings.hasTransientTouchInput
                            )

                    // Once a cell has shown its close button it keeps it: making one costs about 2 ms.
                    property bool closeMade: false
                    onWantsCloseChanged: if (wantsClose) closeMade = true
                    Component.onCompleted: if (wantsClose) closeMade = true

                    Accessible.name: row ? row.caption : ""
                    Accessible.role: Accessible.ListItem

                    onClicked: {
                        tabBox.model.activate(index);
                    }

                    ColumnLayout {
                        id: columnLayout
                        z: 0
                        spacing: thumbnailGridView.columnSpacing
                        anchors.fill: parent
                        anchors.leftMargin: hoverItem.margins.left * 2
                        anchors.topMargin: hoverItem.margins.top * 2
                        anchors.rightMargin: hoverItem.margins.right * 2
                        anchors.bottomMargin: hoverItem.margins.bottom * 2


                        // KWin.WindowThumbnail needs a container
                        // otherwise it will be drawn the same size as the parent ColumnLayout
                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true

                            KWin.WindowThumbnail {
                                anchors.fill: parent
                                wId: model.wid
                            }

                            Kirigami.Icon {
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.verticalCenter: parent.bottom
                                anchors.verticalCenterOffset: Math.round(-thumbnailGridView.iconSize / 4)
                                width: thumbnailGridView.iconSize
                                height: thumbnailGridView.iconSize

                                source: thumbnailGridItem.row ? thumbnailGridItem.row.icon : undefined
                            }

                            // The close button is made when a cell first shows it.
                            Loader {
                                id: closeLoader
                                anchors {
                                    right: parent.right
                                    top: parent.top
                                    // Deliberately touch the inner edges of the frame
                                    rightMargin: -columnLayout.anchors.rightMargin
                                    topMargin: -columnLayout.anchors.topMargin
                                }
                                active: thumbnailGridItem.closeMade
                                visible: thumbnailGridItem.wantsClose
                                sourceComponent: PlasmaComponents3.Button {
                                    icon.name: 'window-close-symbolic'
                                    onClicked: {
                                        tabBox.model.close(index);
                                    }
                                }
                            }
                        }

                        PlasmaComponents3.Label {
                            Layout.fillWidth: true
                            text: thumbnailGridItem.row ? thumbnailGridItem.row.caption : ""
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                        }
                    }
                } // GridView.delegate

                highlight: KSvg.FrameSvgItem {
                    imagePath: "widgets/viewitem"
                    prefix: "hover"
                }

                onCurrentIndexChanged: {
                    if (tabBox.visible) {
                        tabBox.currentIndex = thumbnailGridView.currentIndex;
                    }
                }
            } // GridView

            Kirigami.PlaceholderMessage {
                anchors.centerIn: parent
                width: parent.width - Kirigami.Units.largeSpacing * 2
                icon.source: "edit-none"
                text: i18ndc("kwin", "@info:placeholder no entries in the task switcher", "No open windows")
                visible: thumbnailGridView.count === 0
            }

            Keys.onPressed: {
                if (event.key == Qt.Key_Left) {
                    thumbnailGridView.moveCurrentIndexLeft();
                } else if (event.key == Qt.Key_Right) {
                    thumbnailGridView.moveCurrentIndexRight();
                } else if (event.key == Qt.Key_Up) {
                    thumbnailGridView.moveCurrentIndexUp();
                } else if (event.key == Qt.Key_Down) {
                    thumbnailGridView.moveCurrentIndexDown();
                } else {
                    return;
                }

                thumbnailGridView.currentIndexChanged(thumbnailGridView.currentIndex);
            }
        } // Dialog.mainItem

        onSceneGraphError: () => {
            // This slot is intentionally left blank, otherwise QtQuick may post a qFatal() message on a graphics reset.
        }
    } // Dialog
}
