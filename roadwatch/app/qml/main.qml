// Road Watch - the car's position and the road sign the unit reports, on the centre screen.
// Qt 5.1 / QtQuick 2.0 only: no ShaderEffect, no layers.
import QtQuick 2.0

Item {
    id: root
    width: 768; height: 1024

    // what the unit tells the app about its place on the screen
    property int safeX: 0
    property int safeY: 0
    property int safeWidth: 768
    property int safeHeight: 1024
    property int freeY: 0
    property int layoutState: 0

    // what the program fills in
    property string status: "Starting"
    property string where: "-"
    property string speed: ""
    property string sign: ""
    property string adas: ""
    property int fixes: 0
    property int sats: 0

    Rectangle { anchors.fill: parent; color: "#0d0f12" }

    Column {
        x: root.safeX + 24
        y: root.safeY + 24
        width: root.safeWidth - 48
        spacing: 14

        Text { text: "Road Watch"; color: "#ffffff"; font.pixelSize: 34; font.bold: true }
        Text {
            text: root.status; color: "#8b939e"; font.pixelSize: 20
            width: parent.width; elide: Text.ElideRight
        }

        Text { text: "ПОЗИЦИЯ"; color: "#6f7883"; font.pixelSize: 18 }
        Text {
            text: root.where; color: "#ffffff"; font.pixelSize: 40; font.bold: true
            width: parent.width; elide: Text.ElideRight
        }
        Text {
            text: "фиксов " + root.fixes + "   спутников " + root.sats
            color: "#8b939e"; font.pixelSize: 20
        }
        Text { text: root.speed; color: "#4cd964"; font.pixelSize: 30 }

        Text { text: "ДОРОЖНЫЙ ЗНАК"; color: "#6f7883"; font.pixelSize: 18; }
        Text {
            text: root.sign.length > 0 ? root.sign : "-"
            color: "#ffd84d"; font.pixelSize: 36; font.bold: true
            width: parent.width; wrapMode: Text.WrapAnywhere
        }
    }

    Text {
        x: root.safeX + 24
        y: root.safeY + root.safeHeight - 240
        width: root.safeWidth - 48
        height: 220
        text: root.adas
        color: "#6f7883"; font.pixelSize: 15
        wrapMode: Text.WrapAnywhere
        elide: Text.ElideRight
    }
}
