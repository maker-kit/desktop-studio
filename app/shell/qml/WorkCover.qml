import QtQuick

Rectangle {
    id: cover
    required property var work
    property int fillMode: Image.PreserveAspectCrop
    readonly property bool ready: artwork.status === Image.Ready
    readonly property string statusText: artwork.status === Image.Loading ? "封面加载中…"
        : artwork.status === Image.Error || work.coverState === "error" ? "封面暂不可用"
        : work.coverState === "unconfigured" ? "封面未连接"
        : work.coverState === "pending" ? "封面加载中…" : "暂无封面"
    color: Theme.surfaceRaised
    clip: true

    Image {
        id: artwork
        objectName: "workCoverImage"
        anchors.fill: parent
        source: cover.work.coverSource || ""
        sourceSize.width: Math.ceil(width * Screen.devicePixelRatio)
        sourceSize.height: Math.ceil(height * Screen.devicePixelRatio)
        asynchronous: true
        fillMode: cover.fillMode
    }
    Column {
        anchors.centerIn: parent
        width: Math.max(0, parent.width - 24)
        spacing: 10
        visible: !cover.ready
        StudioIcon { anchors.horizontalCenter: parent.horizontalCenter; name: "image"; width: 24; height: 24; color: Theme.textMuted }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: cover.statusText
            color: Theme.textMuted
            font.family: Theme.fontFamily
            font.pixelSize: 11
            wrapMode: Text.WordWrap
        }
    }
}
