pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Cavo.Studio

ColumnLayout {
    id: root
    required property AppController controller
    required property var selectedObject
    required property bool editable
    readonly property var project: controller.project
    readonly property bool isImage: !!selectedObject && selectedObject.kind === "image"
    readonly property var traceLink: selectedObject && selectedObject.extensions
        ? selectedObject.extensions.cavoImageTrace : null
    readonly property bool running: project.imageTraceState === "running"
    readonly property var preview: project.imageTracePreview
    readonly property bool previewForSelection: isImage && !!preview.extensions
        && preview.extensions.cavoImageTrace.sourceObjectId === selectedObject.id
    readonly property string relatedId: {
        const objects = project.sceneObjects
        if (traceLink) {
            for (let i = 0; i < objects.length; ++i)
                if (objects[i].id === traceLink.sourceObjectId) return objects[i].id
            return ""
        }
        if (!isImage) return ""
        for (let i = objects.length - 1; i >= 0; --i) {
            const link = objects[i].extensions ? objects[i].extensions.cavoImageTrace : null
            if (link && link.sourceObjectId === selectedObject.id) return objects[i].id
        }
        return ""
    }
    visible: isImage || !!traceLink
    spacing: 8

    Text {
        visible: root.isImage
        text: "提取轮廓"
        color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.DemiBold
    }
    GridLayout {
        visible: root.isImage
        columns: 2; columnSpacing: 7; Layout.fillWidth: true
        Text { text: "阈值 · 0–255"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
        Text { text: "去噪 · 像素"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
        StudioField {
            id: threshold
            objectName: "imageTraceThreshold"
            text: "128"; Layout.fillWidth: true
            enabled: root.editable && !root.running
            validator: IntValidator { bottom: 0; top: 255 }
            Accessible.name: "描摹阈值"
            onTextEdited: if (root.previewForSelection) root.project.cancelImageTrace()
        }
        StudioField {
            id: speckle
            objectName: "imageTraceSpeckle"
            text: "4"; Layout.fillWidth: true
            enabled: root.editable && !root.running
            validator: IntValidator { bottom: 0; top: 128 }
            Accessible.name: "描摹去噪像素数"
            onTextEdited: if (root.previewForSelection) root.project.cancelImageTrace()
        }
    }
    ActionButton {
        objectName: "imageTraceStart"
        visible: root.isImage && !root.running
        text: root.previewForSelection ? "重新提取" : "提取轮廓"
        iconName: "scan-line"; compact: true; Layout.fillWidth: true
        enabled: root.editable && threshold.acceptableInput && speckle.acceptableInput
        onClicked: root.project.traceImage(root.selectedObject.id, Number(threshold.text), Number(speckle.text))
    }
    RowLayout {
        visible: root.isImage && root.project.imageTraceStatus.length > 0
        Layout.fillWidth: true
        BrandActivity { active: root.running; pixelSize: 12 }
        Text {
            objectName: "imageTraceStatus"
            text: root.project.imageTraceStatus
            Layout.fillWidth: true; wrapMode: Text.WordWrap
            color: root.project.imageTraceState === "error" ? Theme.danger : Theme.textMuted
            font.family: Theme.fontFamily; font.pixelSize: 11
        }
    }
    Rectangle {
        visible: root.previewForSelection
        Layout.fillWidth: true; Layout.preferredHeight: 148
        color: Theme.surfaceRaised; radius: 8
        BatchCanvas {
            objectName: "imageTracePreview"
            anchors.fill: parent
            artworkOnly: true; editingEnabled: false
            sceneObjects: root.previewForSelection ? [root.preview] : []
        }
    }
    RowLayout {
        visible: root.running || root.previewForSelection
        Layout.fillWidth: true
        ActionButton {
            objectName: "imageTraceCommit"
            visible: root.previewForSelection
            text: "加入工程"; compact: true; accent: true
            Layout.fillWidth: true; enabled: root.editable
            onClicked: root.project.commitImageTrace()
        }
        ActionButton {
            objectName: "imageTraceCancel"
            text: "取消"; compact: true; Layout.fillWidth: true
            onClicked: root.project.cancelImageTrace()
        }
    }
    ActionButton {
        objectName: "imageTraceRelated"
        visible: root.relatedId.length > 0
        text: root.isImage ? "选择已提取轮廓" : "选择源图片"
        compact: true; Layout.fillWidth: true
        onClicked: root.controller.selectSceneObject(root.relatedId)
    }
}
