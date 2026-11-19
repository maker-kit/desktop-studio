pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Cavo.Studio

Dialog {
    id: dialog
    required property AppController controller
    readonly property var access: controller.deviceAccess
    property bool registering: false
    function submitAccount() {
        if (!access.canChange || !name.text.trim().length || !password.text.trim().length) return
        const secret = password.text
        password.text = ""
        if (registering) access.registerAccount(name.text, secret)
        else access.login(name.text, secret)
    }
    modal: true
    title: "账户与设备"
    width: Math.min(580, parent.width - 32)
    height: Math.min(740, parent.height - 32)
    anchors.centerIn: parent
    padding: 20
    background: Rectangle { color: Theme.surface; radius: 14; border.color: Theme.border }
    header: Text {
        text: dialog.title
        color: Theme.text
        font.family: Theme.fontFamily; font.pixelSize: 16; font.weight: Font.DemiBold
        horizontalAlignment: Text.AlignHCenter
        topPadding: 20; bottomPadding: 8
    }
    onClosed: { password.text = ""; registering = false; connectionLink.text = ""; pin.text = ""; access.clearClaimLink() }
    Connections {
        target: dialog.access
        function onChanged() {
            if (dialog.access.authenticated) { password.text = ""; dialog.registering = false }
            if (dialog.access.hasClaimToken) deviceId.text = dialog.access.claimDeviceId
        }
        function onClaimSucceeded(claimedId) {
            if (deviceId.text.trim() === claimedId) {
                connectionLink.text = ""
                deviceId.text = ""
                pin.text = ""
            }
        }
    }
    contentItem: StudioScrollView {
        id: scroll
        contentWidth: availableWidth
        ColumnLayout {
            width: scroll.availableWidth
            spacing: 12
            Text {
                Layout.fillWidth: true
                text: dialog.access.authenticated ? "已登录 · " + dialog.access.userName : dialog.registering ? "注册 Cavo 账户" : "登录 Cavo 账户"
                color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 13; font.weight: Font.DemiBold
            }
            Text {
                objectName: "deviceSessionOnlyNotice"
                visible: dialog.access.sessionOnly
                Layout.fillWidth: true; wrapMode: Text.WordWrap
                text: "本次演示，退出后不保存登录"
                color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11
            }
            ColumnLayout {
                visible: !dialog.access.authenticated && dialog.access.sessionRestoreState !== "checking"
                Layout.fillWidth: true
                spacing: 8
                StudioField { id: name; objectName: "deviceAccountName"; Layout.fillWidth: true; placeholderText: "账号名"; enabled: dialog.access.canChange; Accessible.name: "账号名" }
                StudioField {
                    id: password; objectName: "deviceAccountPassword"
                    Layout.fillWidth: true; placeholderText: "密码"; echoMode: TextInput.Password
                    enabled: dialog.access.canChange; Accessible.name: "密码"
                    onAccepted: dialog.submitAccount()
                }
                ActionButton {
                    objectName: "deviceAccountLogin"
                    text: dialog.access.busy ? "正在处理…" : dialog.registering ? "注册并登录" : "登录"
                    accent: true; Layout.fillWidth: true
                    enabled: dialog.access.canChange && name.text.trim().length > 0 && password.text.trim().length > 0
                    onClicked: dialog.submitAccount()
                }
                ActionButton {
                    objectName: "deviceAccountMode"
                    text: dialog.registering ? "已有账号？去登录" : "没有账号？注册"
                    Layout.fillWidth: true
                    enabled: dialog.access.canChange
                    onClicked: { dialog.registering = !dialog.registering; password.text = "" }
                }
            }
            ActionButton {
                objectName: "deviceSessionRetry"
                visible: dialog.access.sessionRestoreState === "retry"
                text: "重试恢复登录"
                Layout.fillWidth: true
                enabled: dialog.access.canChange
                onClicked: dialog.access.restoreLogin()
            }
            RowLayout {
                visible: dialog.access.authenticated || dialog.access.sessionOnly
                Layout.fillWidth: true
                ActionButton { text: "刷新设备"; iconName: "refresh-cw"; compact: true; enabled: dialog.access.authenticated && !dialog.access.busy; onClicked: dialog.access.refresh() }
                Item { Layout.fillWidth: true }
                ActionButton { objectName: "deviceAccountLogout"; text: dialog.access.sessionOnly ? "退出本次演示" : "退出登录"; compact: true; enabled: dialog.access.canChange; onClicked: dialog.access.logout() }
            }
            Text {
                objectName: "deviceAccessStatus"
                visible: dialog.access.showAccountStatus
                Layout.fillWidth: true
                text: dialog.access.status
                wrapMode: Text.WordWrap
                color: dialog.access.errorCode ? Theme.danger : Theme.textMuted
                font.family: Theme.fontFamily; font.pixelSize: 11
                Accessible.role: Accessible.StaticText
            }
            ActionButton {
                objectName: "deviceContinueDemo"
                visible: !dialog.access.sessionOnly && (dialog.access.credentialAuthorizationNeeded
                    || ["secure_store", "credential_missing", "credential_authorization_cancelled"].indexOf(dialog.access.errorCode) >= 0)
                text: "继续本次演示（不保存）"
                accent: true; Layout.fillWidth: true
                enabled: dialog.access.canChange
                onClicked: dialog.access.continueDemoSession()
            }
            ActionButton {
                objectName: "deviceCredentialAuthorize"
                visible: dialog.access.credentialAuthorizationNeeded
                text: dialog.access.busy ? "等待系统授权…" : "授权并重试"
                Layout.fillWidth: true
                enabled: dialog.access.canChange
                hoverTip: "由你确认系统钥匙串授权后，读取原身份并重试连接"
                onClicked: dialog.access.authorizeCredentialsAndRetry()
            }
            Text {
                objectName: "deviceJobSwitchGuard"
                visible: dialog.access.jobChangeBlocked && !dialog.access.busy
                Layout.fillWidth: true; wrapMode: Text.WordWrap
                text: "准备、加工或设备终态未知时，完成同步后才能切换设备或账户。"
                color: Theme.warning; font.family: Theme.fontFamily; font.pixelSize: 11
            }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.border }
            Text { text: "我的设备"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 13; font.weight: Font.DemiBold }
            Text {
                visible: dialog.access.listState === "empty" || !dialog.access.authenticated
                text: dialog.access.authenticated ? "尚无已绑定设备，在下方添加。" : "登录后显示属于该账户的设备。"
                color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11
            }
            Repeater {
                model: dialog.access.devices
                delegate: Rectangle {
                    id: deviceRow
                    required property var modelData
                    readonly property bool connectionTarget: dialog.access.connectionDeviceId === modelData.device_id
                    readonly property bool connected: dialog.access.source === "cloud" && dialog.controller.device.deviceId === modelData.device_id && dialog.controller.device.connectionState === "connected"
                    Layout.fillWidth: true
                    implicitHeight: deviceContent.implicitHeight + 20
                    radius: 9; color: Theme.surfaceRaised
                    border.color: dialog.access.selectedDeviceId === modelData.device_id ? Theme.accent : Theme.border
                    RowLayout {
                        id: deviceContent
                        anchors.fill: parent; anchors.margins: 10
                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 3
                            Text { Layout.fillWidth: true; text: deviceRow.modelData.device_name; elide: Text.ElideRight; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12 }
                            Text { Layout.fillWidth: true; text: deviceRow.modelData.device_id; elide: Text.ElideMiddle; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10 }
                            Text { text: "Cloud · " + (deviceRow.modelData.presence === "online" ? "在线" : "离线") + "  /  " + (deviceRow.modelData.claim_state === "ready" ? "已绑定" : "绑定处理中"); color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10 }
                            Text {
                                objectName: "deviceConnectionStatus-" + deviceRow.modelData.device_id
                                visible: deviceRow.connectionTarget
                                text: dialog.access.connectionStatus
                                Layout.fillWidth: true; wrapMode: Text.WordWrap
                                color: dialog.access.connectionFailed ? Theme.danger : deviceRow.connected ? Theme.success : Theme.textMuted
                                font.family: Theme.fontFamily; font.pixelSize: 10
                            }
                        }
                        ActionButton {
                            objectName: "deviceConnect-" + deviceRow.modelData.device_id
                            text: deviceRow.connectionTarget && dialog.access.connectionBusy ? "连接中…" : deviceRow.connected ? "已连接" : deviceRow.connectionTarget && dialog.access.connectionFailed ? "重试连接" : "选择连接"; compact: true
                            enabled: !deviceRow.connected && !dialog.access.connectionBusy && dialog.access.canChange && dialog.access.authenticated && deviceRow.modelData.claim_state === "ready" && deviceRow.modelData.lifecycle === "active" && deviceRow.modelData.provisioning_state === "ready"
                            onClicked: dialog.access.selectDevice(deviceRow.modelData.device_id)
                        }
                    }
                }
            }
            ColumnLayout {
                visible: dialog.access.authenticated
                Layout.fillWidth: true; spacing: 8
                Text { text: "添加设备"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 13; font.weight: Font.DemiBold }
                Text { Layout.fillWidth: true; text: "在设备端查看设备 ID 和八位 PIN，或粘贴设备显示的连接码。"; wrapMode: Text.WordWrap; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
                RowLayout {
                    Layout.fillWidth: true
                    StudioField { id: connectionLink; objectName: "deviceClaimLink"; Layout.fillWidth: true; placeholderText: "粘贴 cavo:// 设备连接码"; Accessible.name: "设备连接码"; enabled: dialog.access.canChange }
                    ActionButton { text: "解析"; compact: true; enabled: dialog.access.canChange && connectionLink.text.length > 0; onClicked: { dialog.access.parseClaimLink(connectionLink.text); connectionLink.text = ""; pin.text = "" } }
                }
                StudioField { id: deviceId; objectName: "deviceClaimId"; Layout.fillWidth: true; placeholderText: "设备 ID"; Accessible.name: "设备 ID"; enabled: dialog.access.canChange; maximumLength: 128 }
                StudioField { id: pin; objectName: "deviceClaimPin"; Layout.fillWidth: true; placeholderText: dialog.access.hasClaimToken ? "已读取短期连接码，无需输入 PIN" : "八位 PIN（保留前导零）"; Accessible.name: "八位 PIN"; echoMode: TextInput.Password; maximumLength: 8; inputMethodHints: Qt.ImhDigitsOnly; enabled: dialog.access.canChange && !dialog.access.hasClaimToken }
                RowLayout {
                    ActionButton { text: "确认认领"; objectName: "deviceClaimConfirm"; accent: true; enabled: dialog.access.canChange && deviceId.text.trim().length > 0 && (dialog.access.hasClaimToken || pin.text.length === 8); onClicked: { dialog.access.claim(deviceId.text, pin.text); pin.text = "" } }
                    ActionButton { visible: dialog.access.hasClaimToken; text: "改用 PIN"; compact: true; onClicked: dialog.access.clearClaimLink() }
                }
            }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.border }
            Text { text: "附近设备 · 局域网"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 13; font.weight: Font.DemiBold }
            Text { Layout.fillWidth: true; text: dialog.access.lanStatus; wrapMode: Text.WordWrap; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
            RowLayout {
                Layout.fillWidth: true
                StudioField { id: lanAddress; Layout.fillWidth: true; placeholderText: "局域网设备地址"; Accessible.name: "局域网设备地址" }
                ActionButton { text: "核对地址"; compact: true; enabled: lanAddress.text.trim().length > 0; onClicked: dialog.access.inspectLanAddress(lanAddress.text) }
            }
            ColumnLayout {
                visible: dialog.access.demoAvailable
                Layout.fillWidth: true; spacing: 6
                Text { Layout.fillWidth: true; text: "开发预配设备 · App B → A（独立于账户资产）"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
                ActionButton { text: dialog.access.source === "demo" ? "开发连接已选中" : "切换到开发预配连接"; compact: true; enabled: dialog.access.canChange && dialog.access.source !== "demo"; onClicked: dialog.access.useDemo() }
            }
        }
    }
    footer: DialogButtonBox {
        background: Item {}
        ActionButton { text: "关闭"; compact: true; DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
        onRejected: dialog.close()
    }
}
