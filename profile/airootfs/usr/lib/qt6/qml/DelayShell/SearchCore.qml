pragma Singleton
import QtQuick
import org.kde.milou as Milou

// The one KRunner (Milou) model of the shell. Start and the command bar each had their own: two runner
// managers, every runner plugin loaded twice with its own thread, for two popups of which only one is
// ever typed into at a time. They take turns now: `owner` is the SearchModel whose query is being answered.
Milou.ResultsModel {
    property var owner: null
    limit: 12
}