// fmplay - the stations of fmplay.ru: a list of logos, a big now-playing tile, and the stream.
//
// Qt 5.1 / QtQuick 2.0 only: no ShaderEffect, no ShaderEffectSource, no layers.
// The C++ side (src/shell.cpp) pushes the catalog in as one long text, "key\tname\tlogo\turl" per line.
import QtQuick 2.0

Item {
    id: plane
    width: 768; height: 1024

    // ---- what the C++ side fills in ----
    property int safeX: 0
    property int safeY: 0
    property int safeWidth: 768
    property int safeHeight: 1024
    property int freeY: 0
    property int layoutState: 0            // 2 closed on the home screen, 3 open there, 4 full view
    property string catalog: ""            // one line per station
    property int loading: 1                // 1: the list is on its way
    // The program downloads the station pictures itself (Qt's Image cannot fetch http on this unit)
    // and hands over local file URLs in the catalog's logo field.
    property int playing: 0                // 1: a stream is running
    property string nowName: ""
    property string nowKey: ""
    property string status: "Loading the stations"

    signal stationChosen(string key, string url, string name)
    signal stopAsked()
    signal reloadAsked()

    // ---- the catalog, split once ----
    property var stations: []
    property var logoMap: ({})             // key -> the picture's URL: the pictures come later, one by one
    property int count: 0                  // how many stations the catalog has
    function logoOf(key) {
        var l = logoMap[key]
        return l === undefined ? "" : l
    }
    onCatalogChanged: {
        var out = []
        var logos = {}
        if (catalog.length > 0) {
            var lines = catalog.split("\n")
            for (var i = 0; i < lines.length; i++) {
                if (lines[i].length === 0) continue
                var p = lines[i].split("\t")
                if (p.length < 4) continue
                // the program hands the local file URL of the picture ("file:///...") in the logo field
                out.push({ key: p[0], name: p[1], logo: p[2], url: p[3] })
                logos[p[0]] = p[2]
            }
        }
        // the catalog comes again as each picture arrives: only the pictures changed then, and the list keeps its place
        var same = out.length === stations.length
        if (same) {
            for (var k = 0; k < out.length; k++) {
                if (out[k].key !== stations[k].key || out[k].name !== stations[k].name || out[k].url !== stations[k].url) { same = false; break }
            }
        }
        if (!same) stations = out
        logoMap = logos
        count = out.length
    }

    Rectangle { anchors.fill: parent; color: "#0d0f12" }

    // ---- the now-playing tile ----
    Rectangle {
        id: header
        x: plane.safeX; y: plane.safeY
        width: plane.safeWidth
        height: 190
        color: "#15181d"

        Image {
            id: nowArt
            x: 18; y: 18; width: 154; height: 154
            fillMode: Image.PreserveAspectFit
            source: plane.nowKey.length > 0 ? plane.nowLogoOf(plane.nowKey) : ""
            onStatusChanged: if (status === Image.Error) source = ""
        }
        Text {
            id: nowTitle
            x: 190; y: 40; width: header.width - 210
            color: "#ffffff"; font.pixelSize: 40; font.bold: true
            elide: Text.ElideRight
            text: plane.nowName.length > 0 ? plane.nowName : "fmplay"
        }
        Text {
            x: 190; y: 96; width: header.width - 210
            color: plane.playing ? "#4cd964" : "#8b939e"
            font.pixelSize: 22
            text: plane.playing ? "Playing" : (plane.status.length > 0 ? plane.status : plane.count + " stations")
            elide: Text.ElideRight
        }
        Rectangle {
            id: stopBtn
            x: 190; y: 132; width: 130; height: 44; radius: 8
            color: stopArea.pressed ? "#2b3138" : "#22272e"
            visible: plane.playing === 1
            Text { anchors.centerIn: parent; color: "#ffffff"; font.pixelSize: 20; text: "Stop" }
            MouseArea { id: stopArea; anchors.fill: parent; onClicked: plane.stopAsked() }
        }
    }

    // ---- the list of stations ----
    ListView {
        id: list
        x: plane.safeX
        y: header.y + header.height + 6
        width: plane.safeWidth
        height: plane.safeY + plane.safeHeight - y - 6
        clip: true
        model: plane.stations
        cacheBuffer: 2048
        delegate: Rectangle {
            width: list.width
            height: 92
            color: (index % 2 === 0) ? "#111419" : "#0f1216"
            Image {
                x: 14; y: 10; width: 72; height: 72
                fillMode: Image.PreserveAspectFit
                source: plane.logoOf(modelData.key)
                onStatusChanged: if (status === Image.Error) source = ""
            }
            Text {
                x: 100; y: 18; width: parent.width - 120
                color: modelData.key === plane.nowKey && plane.playing ? "#4cd964" : "#e8eaee"
                font.pixelSize: 26
                elide: Text.ElideRight
                text: modelData.name
            }
            Text {
                x: 100; y: 52; width: parent.width - 120
                color: "#6f7883"; font.pixelSize: 18
                elide: Text.ElideRight
                text: modelData.key === plane.nowKey && plane.playing ? "now playing" : ""
            }
            MouseArea {
                anchors.fill: parent
                onClicked: plane.stationChosen(modelData.key, modelData.url, modelData.name)
            }
        }
    }

    function nowLogoOf(key) {
        return logoOf(key)
    }

    Component.onCompleted: reloadAsked()
}
