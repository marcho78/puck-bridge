import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1000
    height: 680
    minimumWidth: 740
    minimumHeight: 500
    visible: true
    title: "Puck"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    // 0 = Activity feed, 1 = Shortcuts
    property int mode: 0
    readonly property bool typing: shortcutDialog.opened || puckIpDialog.opened || nameDialog.opened
    readonly property color surfaceColor: theme.colors.lighter_background || theme.background
    readonly property color borderColor: theme.colors.selection || (theme.light ? "#cbd5e1" : "#2e3440")
    readonly property color mutedColor: theme.colors.muted || theme.colors.dark_foreground || theme.foreground

    component ActionButton: Button {
        id: ctrl
        property bool primary: false
        property bool subtle: false
        implicitHeight: 36
        leftPadding: 14
        rightPadding: 14
        focusPolicy: Qt.NoFocus
        Material.roundedScale: theme.radius
        background: Rectangle {
            radius: theme.radius
            color: ctrl.primary
                ? theme.accent
                : (ctrl.subtle
                    ? (ctrl.hovered ? win.borderColor : "transparent")
                    : (ctrl.hovered ? win.borderColor : win.surfaceColor))
            border.width: ctrl.primary || ctrl.subtle ? 0 : 1
            border.color: win.borderColor
            opacity: ctrl.down ? 0.82 : 1.0
        }
        contentItem: Label {
            text: ctrl.text
            font.pixelSize: 13
            font.weight: ctrl.primary ? Font.DemiBold : Font.Medium
            color: ctrl.primary ? theme.accentForeground : theme.foreground
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
    }

    function bannerText(code) {
        if (code === "url_copied") return qsTr("Bridge URL copied")
        if (code === "secret_copied") return qsTr("Bridge secret copied")
        if (code === "secret_rotated") return qsTr("Bridge secret rotated")
        if (code === "firewall_copied") return qsTr("UFW rule copied")
        if (code === "shortcut_saved") return qsTr("Shortcut saved")
        if (code === "bridge_restarted") return qsTr("Bridge restarted")
        if (code === "name_saved") return qsTr("Machine name saved")
        return ""
    }

    Shortcut { sequence: "?"; enabled: !win.typing; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; enabled: !win.typing; onActivated: Qt.quit() }
    Shortcut { sequence: "Space"; enabled: !win.typing; onActivated: backend.toggleServer() }
    Shortcut { sequence: "Ctrl+R"; enabled: !win.typing; onActivated: backend.restartBridge() }
    Shortcut { sequence: "E"; enabled: !win.typing; onActivated: nameDialog.open() }
    Shortcut { sequence: "U"; enabled: !win.typing; onActivated: backend.copyUrl() }
    Shortcut { sequence: "C"; enabled: !win.typing; onActivated: backend.copySecret() }
    Shortcut { sequence: "R"; enabled: !win.typing; onActivated: backend.rotateSecret() }
    Shortcut { sequence: "N"; enabled: !win.typing; onActivated: shortcutDialog.open() }
    Shortcut { sequence: "1"; enabled: !win.typing; onActivated: win.mode = 0 }
    Shortcut { sequence: "2"; enabled: !win.typing; onActivated: win.mode = 1 }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
            anchors.fill: parent
            spacing: 0

            // Left control rail: bridge connection, pairing details, and quick controls.
            Rectangle {
                Layout.preferredWidth: 360
                Layout.fillHeight: true
                color: win.surfaceColor

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 20
                    spacing: 14

                    // Header & status badge
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        Rectangle {
                            Layout.preferredWidth: 42
                            Layout.preferredHeight: 42
                            radius: 21
                            color: backend.running ? theme.accent : win.borderColor

                            Row {
                                anchors.centerIn: parent
                                spacing: 6
                                Rectangle {
                                    width: 6
                                    height: 11
                                    radius: 3
                                    color: backend.running ? theme.accentForeground : theme.foreground
                                }
                                Rectangle {
                                    width: 6
                                    height: 11
                                    radius: 3
                                    color: backend.running ? theme.accentForeground : theme.foreground
                                }
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            Label {
                                Layout.fillWidth: true
                                text: "Puck"
                                font.pixelSize: 20
                                font.bold: true
                                elide: Text.ElideRight
                            }

                            Label {
                                objectName: "statusLabel"
                                Layout.fillWidth: true
                                text: backend.backgroundRunning
                                    ? qsTr("Background service · port %1").arg(backend.port)
                                    : (backend.running
                                        ? qsTr("Listening on port %1").arg(backend.port)
                                        : qsTr("Bridge stopped"))
                                font.pixelSize: 12
                                color: backend.running ? theme.accent : win.mutedColor
                                elide: Text.ElideRight
                            }
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        visible: backend.statusError !== ""
                        text: backend.statusError
                        color: theme.colors.red || theme.accent
                        wrapMode: Text.Wrap
                        font.pixelSize: 12
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        ActionButton {
                            id: toggleButton
                            objectName: "toggleButton"
                            Layout.fillWidth: true
                            text: backend.running ? qsTr("Stop Bridge") : qsTr("Start Bridge")
                            primary: !backend.running
                            onClicked: backend.toggleServer()
                        }

                        ActionButton {
                            id: restartButton
                            objectName: "restartButton"
                            text: qsTr("Restart")
                            onClicked: backend.restartBridge()
                        }
                    }

                    // Pairing info card
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: pairCol.implicitHeight + 24
                        radius: theme.radius
                        color: theme.background
                        border.width: 1
                        border.color: win.borderColor

                        ColumnLayout {
                            id: pairCol
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 10

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                Label {
                                    objectName: "machineNameLabel"
                                    Layout.fillWidth: true
                                    text: backend.machineName
                                    font.pixelSize: 13
                                    font.bold: true
                                    elide: Text.ElideRight
                                }

                                ActionButton {
                                    text: qsTr("Rename")
                                    subtle: true
                                    implicitHeight: 28
                                    onClicked: nameDialog.open()
                                }
                            }

                            Label {
                                objectName: "urlLabel"
                                Layout.fillWidth: true
                                text: backend.bridgeUrl
                                font.pixelSize: 12
                                elide: Text.ElideMiddle
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                ActionButton {
                                    Layout.fillWidth: true
                                    text: qsTr("Copy URL")
                                    onClicked: backend.copyUrl()
                                }

                                ActionButton {
                                    Layout.fillWidth: true
                                    text: qsTr("Copy Secret")
                                    onClicked: backend.copySecret()
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                Label {
                                    Layout.fillWidth: true
                                    text: backend.maskedSecret
                                    font.pixelSize: 11
                                    color: win.mutedColor
                                    elide: Text.ElideRight
                                }

                                ActionButton {
                                    text: qsTr("Rotate")
                                    subtle: true
                                    implicitHeight: 30
                                    onClicked: backend.rotateSecret()
                                }
                            }
                        }
                    }

                    // Live Hyprland context card
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: ctxCol.implicitHeight + 24
                        radius: theme.radius
                        color: theme.background
                        border.width: 1
                        border.color: win.borderColor

                        ColumnLayout {
                            id: ctxCol
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 6

                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Desktop Context")
                                font.pixelSize: 12
                                font.bold: true
                                color: win.mutedColor
                            }

                            Label {
                                objectName: "contextWindow"
                                Layout.fillWidth: true
                                text: backend.activeWindowClass !== ""
                                    ? qsTr("Workspace %1 · %2").arg(backend.activeWorkspace).arg(backend.activeWindowClass)
                                    : qsTr("Workspace %1").arg(backend.activeWorkspace)
                                font.pixelSize: 13
                                elide: Text.ElideRight
                            }

                            Label {
                                Layout.fillWidth: true
                                visible: backend.activeWindowTitle !== ""
                                text: backend.activeWindowTitle
                                font.pixelSize: 11
                                color: win.mutedColor
                                elide: Text.ElideRight
                            }
                        }
                    }

                    // Quick test & utility actions
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            ActionButton {
                                Layout.fillWidth: true
                                text: qsTr("Test Toast")
                                onClicked: backend.runAction("notify", "Puck bridge ready")
                            }

                            ActionButton {
                                Layout.fillWidth: true
                                text: qsTr("Copy UFW")
                                onClicked: backend.copyFirewallRule()
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            ActionButton {
                                Layout.fillWidth: true
                                text: backend.puckIp !== "" ? qsTr("Puck Console") : qsTr("Set Puck IP")
                                onClicked: backend.puckIp !== "" ? backend.openPuckConsole() : puckIpDialog.open()
                            }

                            ActionButton {
                                visible: backend.puckIp !== ""
                                text: qsTr("IP")
                                onClicked: puckIpDialog.open()
                            }
                        }
                    }

                    Item { Layout.fillHeight: true }

                    Label {
                        objectName: "bannerLabel"
                        Layout.fillWidth: true
                        visible: backend.banner !== ""
                        text: win.bannerText(backend.banner)
                        color: theme.accent
                        font.pixelSize: 12
                        font.bold: true
                        elide: Text.ElideRight
                    }

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Press ? for shortcuts")
                        font.pixelSize: 11
                        color: win.mutedColor
                    }
                }
            }

            Rectangle {
                Layout.preferredWidth: 1
                Layout.fillHeight: true
                color: win.borderColor
                opacity: 0.6
            }

            // Right main pane: Activity feed & Shortcuts manager
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                // Mode bar
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 60
                    color: theme.background

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 24
                        anchors.rightMargin: 24
                        spacing: 10

                        ActionButton {
                            id: activityTab
                            objectName: "activityTab"
                            text: qsTr("Activity (%Ln)", "", backend.requestCount)
                            primary: win.mode === 0
                            subtle: win.mode !== 0
                            onClicked: win.mode = 0
                        }

                        ActionButton {
                            id: shortcutsTab
                            objectName: "shortcutsTab"
                            text: qsTr("Shortcuts")
                            primary: win.mode === 1
                            subtle: win.mode !== 1
                            onClicked: win.mode = 1
                        }

                        Item { Layout.fillWidth: true }

                        ActionButton {
                            visible: win.mode === 0 && backend.activity.length > 0
                            text: qsTr("Clear")
                            subtle: true
                            onClicked: backend.clearActivity()
                        }

                        ActionButton {
                            id: addShortcutButton
                            objectName: "addShortcutButton"
                            visible: win.mode === 1
                            text: qsTr("New Shortcut")
                            primary: true
                            onClicked: shortcutDialog.open()
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    color: win.borderColor
                    opacity: 0.6
                }

                StackLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    currentIndex: win.mode

                    // Page 0: Live Puck activity feed
                    Item {
                        ListView {
                            id: activityList
                            objectName: "activityList"
                            anchors.fill: parent
                            anchors.margins: 20
                            clip: true
                            spacing: 8
                            model: backend.activity
                            delegate: Rectangle {
                                required property var modelData
                                width: ListView.view.width
                                height: rowCol.implicitHeight + 20
                                radius: theme.radius
                                color: win.surfaceColor
                                border.width: 1
                                border.color: win.borderColor

                                ColumnLayout {
                                    id: rowCol
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 4

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 8

                                        Label {
                                            text: modelData.action + (modelData.arg ? " " + modelData.arg : "")
                                            font.bold: true
                                            font.pixelSize: 13
                                            Layout.fillWidth: true
                                            elide: Text.ElideRight
                                        }

                                        Label {
                                            text: modelData.ok ? qsTr("OK") : qsTr("Error")
                                            font.pixelSize: 11
                                            font.bold: true
                                            color: modelData.ok ? theme.accent : (theme.colors.red || theme.foreground)
                                        }

                                        Label {
                                            text: modelData.time
                                            font.pixelSize: 11
                                            color: win.mutedColor
                                        }
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        text: modelData.message + " · " + modelData.source
                                        font.pixelSize: 12
                                        color: win.mutedColor
                                        wrapMode: Text.Wrap
                                    }
                                }
                            }
                        }

                        ColumnLayout {
                            anchors.centerIn: parent
                            width: Math.min(parent.width - 64, 420)
                            visible: activityList.count === 0
                            spacing: 10

                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                text: qsTr("Ready for Puck OS")
                                font.pixelSize: 20
                                font.bold: true
                            }

                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                wrapMode: Text.Wrap
                                text: qsTr("Copy the Bridge URL and Secret into Puck Console, then ask SI Puck to control workspaces, media, volume, themes, or shortcuts.")
                                color: win.mutedColor
                            }
                        }
                    }

                    // Page 1: Configured allowlisted shortcuts
                    Item {
                        ListView {
                            id: shortcutsList
                            objectName: "shortcutsList"
                            anchors.fill: parent
                            anchors.margins: 20
                            clip: true
                            spacing: 8
                            model: backend.shortcuts
                            delegate: Rectangle {
                                required property var modelData
                                width: ListView.view.width
                                height: scRow.implicitHeight + 20
                                radius: theme.radius
                                color: win.surfaceColor
                                border.width: 1
                                border.color: win.borderColor

                                RowLayout {
                                    id: scRow
                                    anchors.fill: parent
                                    anchors.margins: 12
                                    spacing: 10

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2

                                        Label {
                                            Layout.fillWidth: true
                                            text: modelData.name
                                            font.bold: true
                                            font.pixelSize: 14
                                            elide: Text.ElideRight
                                        }

                                        Label {
                                            Layout.fillWidth: true
                                            text: modelData.command
                                            font.pixelSize: 12
                                            color: win.mutedColor
                                            elide: Text.ElideRight
                                        }
                                    }

                                    ActionButton {
                                        text: qsTr("Run")
                                        implicitHeight: 32
                                        onClicked: backend.runAction("shortcut", modelData.name)
                                    }

                                    ActionButton {
                                        text: qsTr("Remove")
                                        subtle: true
                                        implicitHeight: 32
                                        onClicked: backend.removeShortcut(modelData.name)
                                    }
                                }
                            }
                        }

                        Label {
                            anchors.centerIn: parent
                            visible: shortcutsList.count === 0
                            text: qsTr("Press N to add a shortcut")
                            color: win.mutedColor
                        }
                    }
                }
            }
        }
    }

    Dialog {
        id: shortcutDialog
        objectName: "shortcutDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("New Shortcut")
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.width: 1
            border.color: win.borderColor
            radius: theme.radius
        }
        standardButtons: Dialog.Ok | Dialog.Cancel
        onOpened: {
            scNameField.text = ""
            scCmdField.text = ""
            scNameField.forceActiveFocus()
        }
        onAccepted: backend.addShortcut(scNameField.text, scCmdField.text)

        ColumnLayout {
            implicitWidth: 360
            spacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            TextField {
                id: scNameField
                objectName: "scNameField"
                Layout.fillWidth: true
                placeholderText: qsTr("Shortcut name (e.g. work)")
                onAccepted: scCmdField.forceActiveFocus()
            }

            TextField {
                id: scCmdField
                objectName: "scCmdField"
                Layout.fillWidth: true
                placeholderText: qsTr("Command (e.g. omarchy launch terminal)")
                onAccepted: shortcutDialog.accept()
            }
        }
    }

    Dialog {
        id: nameDialog
        objectName: "nameDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("Machine Name")
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.width: 1
            border.color: win.borderColor
            radius: theme.radius
        }
        standardButtons: Dialog.Ok | Dialog.Cancel
        onOpened: {
            machineNameField.text = backend.machineName
            machineNameField.selectAll()
            machineNameField.forceActiveFocus()
        }
        onAccepted: backend.setMachineName(machineNameField.text)

        TextField {
            id: machineNameField
            objectName: "machineNameField"
            implicitWidth: 320
            placeholderText: qsTr("e.g. Main, Hermes, Lenovo")
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            onAccepted: nameDialog.accept()
        }
    }

    Dialog {
        id: puckIpDialog
        objectName: "puckIpDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("Puck LAN IP")
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.width: 1
            border.color: win.borderColor
            radius: theme.radius
        }
        standardButtons: Dialog.Ok | Dialog.Cancel
        onOpened: {
            puckIpField.text = backend.puckIp
            puckIpField.forceActiveFocus()
        }
        onAccepted: backend.setPuckIp(puckIpField.text)

        TextField {
            id: puckIpField
            objectName: "puckIpField"
            implicitWidth: 320
            placeholderText: qsTr("e.g. 192.168.1.134")
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            onAccepted: puckIpDialog.accept()
        }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        background: Rectangle {
            color: theme.background
            border.width: 1
            border.color: win.borderColor
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 8
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: [
                    { keys: "Space", action: qsTr("Start or stop the bridge") },
                    { keys: "Ctrl+R", action: qsTr("Restart the bridge service") },
                    { keys: "E", action: qsTr("Rename this machine") },
                    { keys: "U", action: qsTr("Copy bridge URL") },
                    { keys: "C", action: qsTr("Copy bridge secret") },
                    { keys: "R", action: qsTr("Rotate bridge secret") },
                    { keys: "N", action: qsTr("Add a shortcut") },
                    { keys: "1 / 2", action: qsTr("Switch Activity and Shortcuts") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24

                    Label {
                        Layout.preferredWidth: 72
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                    }
                    Label { text: modelData.action }
                }
            }
        }
    }
}
