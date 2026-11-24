import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Cavo.Studio

Item {
    id: root
    required property AppController controller
    required property string page
    onPageChanged: {
        pendingCloudWorkId = ""
        if (cloudDetail) cloudDetail.close()
        if (page === "community") controller.refreshCommunity()
    }
    signal navigateRequested(string page)
    signal newProjectRequested(string prompt)
    signal openProjectRequested()
    signal importArchiveRequested()
    signal recentProjectRequested(string id)
    signal relocateProjectRequested(var record)
    signal removeProjectRequested(var record)
    signal renameProjectRequested(var record)
    signal openCloudProjectRequested()
    signal enterWorkspaceRequested()
    signal settingsRequested()
    signal devicesRequested()
    property var previewWork: ({})
    property string pendingCloudWorkId: ""
    property int suggestionIndex: 0
    property int suggestionChars: 0
    property bool suggestionHolding: false
    property bool applicationActive: Qt.application.state === Qt.ApplicationActive
    property bool reduceMotion: Qt.styleHints.accessibility.motionPreference === Qt.MotionPreference.ReducedMotion
    readonly property var suggestions: ["生成一个 300 × 200 × 120 mm 的活动盖榫卯收纳盒独立方案", "生成一张 1200 × 700 × 740 mm 的单板榫卯桌独立方案"]
    readonly property string suggestion: suggestions[suggestionIndex]

    function submit() {
        if (homePrompt.inputMethodComposing) return
        if (!homePrompt.text.trim()) {
            homePrompt.text = suggestion
            homePrompt.forceActiveFocus()
            return
        }
        newProjectRequested(homePrompt.text.trim())
    }
    function showPreview(work) {
        previewWork = work
        previewDialog.open()
    }

    Connections {
        target: root.controller.community
        function onStateChanged() {
            if (root.controller.community.state === "error") root.pendingCloudWorkId = ""
            if (root.page === "community" && root.pendingCloudWorkId
                && root.controller.community.state === "ready"
                && root.controller.community.workDetail.work_id === root.pendingCloudWorkId) {
                root.pendingCloudWorkId = ""
                cloudDetail.open()
            }
        }
    }

    Timer {
        objectName: "homeSuggestionTimer"
        interval: root.suggestionHolding ? 2000 : 70
        repeat: true
        running: root.visible && root.page === "home" && root.applicationActive
            && !root.reduceMotion && !homePrompt.inputMethodComposing && !homePrompt.text.length
        onTriggered: {
            if (root.suggestionHolding) {
                root.suggestionIndex = (root.suggestionIndex + 1) % root.suggestions.length
                root.suggestionChars = 0
                root.suggestionHolding = false
            } else if (root.suggestionChars < root.suggestion.length) {
                ++root.suggestionChars
                root.suggestionHolding = root.suggestionChars === root.suggestion.length
            }
        }
    }

    Rectangle {
        width: 64
        height: parent.height
        color: Theme.surface
        Rectangle { anchors.right: parent.right; height: parent.height; width: 1; color: Theme.border }
        RailButton {
            id: homeNavigation
            objectName: "homeNavigationHome"
            anchors.top: parent.top; anchors.topMargin: 13
            anchors.horizontalCenter: parent.horizontalCenter
            iconName: "house"; text: "首页"
            active: root.page === "home"
            onClicked: root.navigateRequested("home")
        }
        RailButton {
            id: communityNavigation
            objectName: "homeNavigationCommunity"
            anchors.top: homeNavigation.bottom; anchors.topMargin: 5
            anchors.horizontalCenter: parent.horizontalCenter
            iconName: "cloud"; text: "社区灵感"
            active: root.page === "community"
            onClicked: root.navigateRequested("community")
        }
        RailButton {
            objectName: "homeNavigationDevices"
            anchors.top: communityNavigation.bottom; anchors.topMargin: 5
            anchors.horizontalCenter: parent.horizontalCenter
            iconName: "printer"; text: "设备"
            onClicked: root.devicesRequested()
        }
        RailButton { anchors.bottom: parent.bottom; anchors.bottomMargin: 10; anchors.horizontalCenter: parent.horizontalCenter; iconName: "settings-2"; text: "设置"; onClicked: root.settingsRequested() }
    }
    StudioScrollView {
        id: homeScroll
        anchors.fill: parent
        anchors.leftMargin: 64
        contentWidth: availableWidth
        readonly property real sidePadding: Math.max(24, Math.min(64, availableWidth * 0.04))
        ColumnLayout {
            id: content
            objectName: "homeContent"
            width: Math.floor(Math.min(1440, homeScroll.availableWidth - homeScroll.sidePadding * 2) / 2) * 2
            x: (homeScroll.availableWidth - width) / 2
            y: Math.max(24, Math.min(48, homeScroll.height * 0.05))
            spacing: 18

            ActionButton { visible: root.page !== "home"; text: "返回首页"; iconName: "arrow-left"; flat: true; compact: true; onClicked: root.navigateRequested("home") }
            Text { visible: root.page !== "home"; text: root.page === "community" ? "社区灵感" : "最近的工程"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 28; font.weight: Font.DemiBold; font.letterSpacing: -1 }
            RowLayout {
                visible: root.page === "home"
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                ActionButton { text: "新建作品"; iconName: "plus"; compact: true; enabled: root.controller.project.sdkAvailable && !root.controller.project.busy; onClicked: root.newProjectRequested("") }
                ActionButton { text: "打开工程"; iconName: "folder-open"; compact: true; enabled: root.controller.project.sdkAvailable && !root.controller.workflowBusy; onClicked: root.openProjectRequested() }
                ActionButton { text: "导入归档"; compact: true; flat: true; enabled: root.controller.project.sdkAvailable && !root.controller.workflowBusy; onClicked: root.importArchiveRequested() }
            }
            Item {
                objectName: "homeHero"
                visible: root.page === "home"
                Layout.fillWidth: true
                Layout.topMargin: 4
                Layout.bottomMargin: 10
                implicitHeight: greeting.height + 8 + question.implicitHeight
                Text {
                    id: greeting
                    objectName: "homeGreeting"
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: 39
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    rotation: -3
                    textFormat: Text.RichText
                    text: '<span style="color:' + (Theme.dark ? '#7BD0C3' : '#12786F') + '">hi </span>'
                        + '<span style="color:' + (Theme.dark ? '#FF9AAA' : '#CC586A') + '">c</span>'
                        + '<span style="color:' + (Theme.dark ? '#9FC6FF' : '#407EC4') + '">a</span>'
                        + '<span style="color:' + Theme.brand + '">v</span>'
                        + '<span style="color:' + (Theme.dark ? '#E7BC79' : '#A96C20') + '">o</span>'
                        + '<span style="color:' + (Theme.dark ? '#7AD3AC' : '#16845B') + '">r</span>'
                    font.family: Theme.greetingFontFamily
                    font.pixelSize: 30
                    font.weight: Font.Normal
                    font.letterSpacing: -1
                    Accessible.name: "hi cavor"
                }
                Text { id: question; objectName: "homeQuestion"; anchors.top: greeting.bottom; anchors.topMargin: 8; anchors.left: parent.left; anchors.right: parent.right; horizontalAlignment: Text.AlignHCenter; text: "今天想做点儿什么？"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 14 }
            }
            Rectangle {
                objectName: "homePromptCard"
                visible: root.page === "home"
                Layout.preferredWidth: Math.floor(Math.min(1120, Math.max(640, content.width * 0.78)) / 2) * 2
                Layout.maximumWidth: content.width
                Layout.alignment: Qt.AlignHCenter
                Layout.bottomMargin: 24
                implicitHeight: Math.max(148, Math.min(230, homeScroll.height * 0.2))
                radius: 14
                color: Theme.surface
                border.color: homePrompt.activeFocus ? Theme.accent : Theme.border
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 16
                    TextArea {
                        id: homePrompt
                        objectName: "homePrompt"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        padding: 0
                        placeholderText: root.reduceMotion ? root.suggestion : root.suggestion.slice(0, root.suggestionChars)
                        font.family: Theme.fontFamily
                        font.pixelSize: 14
                        color: Theme.text
                        placeholderTextColor: Theme.textMuted
                        wrapMode: TextEdit.Wrap
                        background: null
                        Keys.onPressed: function(event) {
                            if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && !(event.modifiers & Qt.ShiftModifier)) {
                                if (!inputMethodComposing) root.submit()
                                event.accepted = true
                            }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Text { Layout.fillWidth: true; text: "Enter 开始创作 · Shift+Enter 换行"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10; elide: Text.ElideRight }
                        ActionButton { objectName: "homeSubmit"; text: "开始创作"; iconName: "arrow-up-right"; iconTrailing: true; compact: true; accent: true; implicitHeight: 34; focusPolicy: Qt.TabFocus; enabled: root.controller.project.sdkAvailable && !root.controller.project.busy; onClicked: root.submit() }
                    }
                }
            }
            RowLayout {
                visible: root.page === "home" && root.controller.projectLibrary.records.length > 0
                Layout.fillWidth: true
                Text { text: "继续创作"; font.family: Theme.fontFamily; font.pixelSize: 14; font.weight: Font.DemiBold; color: Theme.text }
                Item { Layout.fillWidth: true }
                ActionButton { text: "最近的工程"; iconName: "arrow-right"; iconTrailing: true; flat: true; compact: true; font.pixelSize: 11; onClicked: root.navigateRequested("recents") }
            }
            GridLayout {
                id: recentGrid
                objectName: "recentProjectGrid"
                visible: (root.page === "home" || root.page === "recents") && root.controller.projectLibrary.records.length > 0
                Layout.fillWidth: true
                columns: Math.min(4, Math.max(1, Math.floor((content.width + columnSpacing) / (185 + columnSpacing))))
                columnSpacing: 12
                rowSpacing: 12
                Repeater {
                    model: root.page === "home" ? root.controller.projectLibrary.records.slice(0, 4) : root.controller.projectLibrary.records
                    RecentProjectCard {
                        required property var modelData
                        compact: root.page === "home"
                        objectName: "recentProjectCard"
                        Layout.fillWidth: true
                        Layout.preferredWidth: (content.width - (recentGrid.columns - 1) * 12) / recentGrid.columns
                        Layout.maximumWidth: Layout.preferredWidth
                        record: modelData
                        onOpenRequested: root.recentProjectRequested(modelData.id)
                        onRelocateRequested: root.relocateProjectRequested(modelData)
                        onRemoveRequested: root.removeProjectRequested(modelData)
                        onRenameRequested: root.renameProjectRequested(modelData)
                    }
                }
            }
            Text {
                visible: root.page === "recents" && root.controller.projectLibrary.ready && !root.controller.projectLibrary.records.length
                text: "尚无最近工程"
                font.family: Theme.fontFamily
                font.pixelSize: 12
                color: Theme.textMuted
            }
            RowLayout {
                visible: root.page !== "recents"
                Layout.fillWidth: true
                Layout.topMargin: 12
                Text { text: root.page === "home" ? "社区灵感" : "本地范例"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 14; font.weight: Font.DemiBold }
                Text { visible: root.page === "home"; text: "本地范例"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10 }
                Item { Layout.fillWidth: true }
                ActionButton { visible: root.page === "home"; text: "查看社区"; iconName: "arrow-right"; iconTrailing: true; flat: true; compact: true; onClicked: root.navigateRequested("community") }
            }
            Flow {
                id: examples
                objectName: "localExampleGrid"
                visible: root.page !== "recents"
                Layout.fillWidth: true
                readonly property int columns: Math.max(1, Math.floor((width + spacing) / (170 + spacing)))
                spacing: 16
                Repeater {
                    model: root.controller.community.localExamples
                    ExampleCard {
                        required property var modelData
                        objectName: "localExampleCard"
                        width: Math.min(220, (examples.width - (examples.columns - 1) * examples.spacing) / examples.columns)
                        portrait: true
                        work: modelData
                        onClicked: root.controller.openLocalExample(modelData.work_id)
                    }
                }
            }
            Text { visible: root.page === "community"; Layout.topMargin: 12; text: "作品与模板"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 14; font.weight: Font.DemiBold }
            Text { objectName: "communityStatus"; visible: root.page === "community"; Layout.fillWidth: true; text: root.controller.community.configured || root.controller.community.state === "error" ? root.controller.community.statusLabel : "云社区尚未连接，可先体验本地范例。"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
            ActionButton { objectName: "communityRetry"; visible: root.page === "community" && (root.controller.community.state === "error" || !root.controller.community.configured); text: "重试"; compact: true; flat: true; enabled: !root.controller.workflowBusy; onClicked: root.controller.refreshCommunity() }
            Flow {
                id: cloudWorks
                objectName: "cloudWorkGrid"
                readonly property int columns: Math.max(1, Math.floor((width + spacing) / (170 + spacing)))
                visible: root.page === "community" && root.controller.community.works.length > 0
                Layout.fillWidth: true
                spacing: 16
                Repeater {
                    model: root.controller.community.works
                    ExampleCard {
                        required property var modelData
                        objectName: "cloudWorkCard"
                        width: Math.min(220, (cloudWorks.width - (cloudWorks.columns - 1) * cloudWorks.spacing) / cloudWorks.columns)
                        portrait: true
                        work: modelData
                        enabled: root.controller.community.state !== "loading"
                        onClicked: {
                            root.pendingCloudWorkId = modelData.work_id
                            root.controller.community.getWork(modelData.work_id)
                        }
                    }
                }
            }
            Item { implicitHeight: 32 }
        }
    }
    Dialog {
        id: cloudDetail
        objectName: "cloudWorkDetail"
        anchors.centerIn: parent
        width: Math.min(480, root.width - 80)
        modal: true
        padding: 20
        background: Rectangle { color: Theme.surface; radius: 14; border.color: Theme.border }
        contentItem: StudioScrollView {
            id: detailScroll
            implicitHeight: Math.min(root.height - 120, detailContent.implicitHeight)
            contentWidth: availableWidth
            ColumnLayout {
                id: detailContent
                width: detailScroll.availableWidth
                spacing: 16
                RowLayout {
                    Layout.fillWidth: true
                    Text { Layout.fillWidth: true; text: root.controller.community.workDetail.title || "作品详情"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 16; font.weight: Font.Medium; wrapMode: Text.WordWrap }
                    ActionButton { text: "关闭作品详情"; iconName: "x"; iconOnly: true; onClicked: cloudDetail.close() }
                }
                WorkCover { objectName: "cloudDetailCover"; Layout.fillWidth: true; Layout.preferredHeight: 180; work: root.controller.community.workDetail; fillMode: Image.PreserveAspectFit }
                Text { Layout.fillWidth: true; text: root.controller.community.workDetail.description || ""; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 12; wrapMode: Text.WordWrap }
                Text { visible: root.controller.community.workDetail.support === "asset"; Layout.fillWidth: true; text: "三维模型素材 · 下载后检查格式兼容性，导入成功后保存为独立工程。"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
                Text {
                    readonly property var attribution: root.controller.community.workDetail.source_attribution || ({})
                    visible: !!attribution.creator || !!attribution.license_id
                    Layout.fillWidth: true
                    text: [attribution.original_title, attribution.creator, attribution.license_id, attribution.source_url].filter(function(value) { return !!value }).join(" · ")
                    textFormat: Text.PlainText
                    color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WrapAnywhere
                }
                Text { visible: !root.controller.community.workDetailOpenable; Layout.fillWidth: true; text: "此作品仅供浏览，未提供当前可导入的工程或模型。"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
                Text { visible: root.controller.community.workDetailOpenable && !root.controller.assets.configured; Layout.fillWidth: true; text: "连接对象存储后可下载作品。"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
                ActionButton {
                    objectName: "openCloudWorkButton"
                    visible: root.controller.community.workDetailOpenable
                    Layout.alignment: Qt.AlignRight
                    text: root.controller.community.workDetail.support === "asset" ? "导入为本地工程" : "打开为本地工程"
                    iconName: "arrow-up-right"
                    iconTrailing: true
                    accent: true
                    enabled: root.controller.assets.configured && !root.controller.workflowBusy
                    onClicked: { root.openCloudProjectRequested(); cloudDetail.close() }
                }
            }
        }
    }
    Dialog {
        id: previewDialog
        anchors.centerIn: parent
        width: Math.min(640, root.width - 80)
        modal: true
        padding: 20
        title: root.previewWork.title || "范例预览"
        standardButtons: Dialog.Close
        background: Rectangle { color: Theme.surface; radius: 14; border.color: Theme.border }
        contentItem: ColumnLayout {
            spacing: 14
            Image { Layout.fillWidth: true; Layout.preferredHeight: 300; source: root.previewWork.coverSource || ""; fillMode: Image.PreserveAspectFit }
            Text { Layout.fillWidth: true; text: root.previewWork.supportNote || ""; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 12; wrapMode: Text.WordWrap }
        }
    }
}
