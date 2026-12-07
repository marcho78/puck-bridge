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
    // 0 = Activity feed, 1 = Shortcuts (Apps & Shortcuts Master-Detail)
    property int mode: 0
    property string selectedProfileApp: ""
    property string profileSearch: ""
    readonly property bool typing: shortcutDialog.opened || skillDialog.opened || skillEditDialog.opened || puckIpDialog.opened || nameDialog.opened

    function filteredProfiles() {
        var list = backend.appProfiles
        var q = profileSearch.trim().toLowerCase()
        if (q === "") return list
        var out = []
        for (var i = 0; i < list.length; ++i) {
            var p = list[i]
            var hay = ((p.app || "") + " " + (p.skillName || "")).toLowerCase()
            if (hay.indexOf(q) >= 0) out.push(p)
        }
        return out
    }

    function currentProfile() {
        var list = backend.appProfiles
        if (!list || list.length === 0) return null
        if (selectedProfileApp !== "") {
            for (var i = 0; i < list.length; ++i) {
                if (list[i].app === selectedProfileApp) return list[i]
            }
        }
        return list[0]
    }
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
        if (code === "skill_attached") return qsTr("Skill attached")
        if (code === "skill_updated") return qsTr("Skill updated")
        if (code === "bridge_restarted") return qsTr("Bridge restarted")
        if (code === "name_saved") return qsTr("Machine name saved")
        return ""
    }

    Shortcut { sequence: "?"; enabled: !win.typing; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; enabled: !win.typing; onActivated: Qt.quit() }
    Shortcut { sequence: "Ctrl+Shift+S"; enabled: !win.typing; onActivated: backend.toggleServer() }
    Shortcut { sequence: "Ctrl+R"; enabled: !win.typing; onActivated: backend.restartBridge() }
    Shortcut { sequence: "E"; enabled: !win.typing; onActivated: nameDialog.open() }
    Shortcut { sequence: "U"; enabled: !win.typing; onActivated: backend.copyUrl() }
    Shortcut { sequence: "C"; enabled: !win.typing; onActivated: backend.copySecret() }
    Shortcut { sequence: "R"; enabled: !win.typing; onActivated: backend.rotateSecret() }
    Shortcut { sequence: "N"; enabled: !win.typing; onActivated: shortcutDialog.open() }
    Shortcut { sequence: "K"; enabled: !win.typing; onActivated: skillDialog.open() }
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
                            id: attachSkillButton
                            objectName: "attachSkillButton"
                            visible: win.mode === 1
                            text: qsTr("Attach Skill")
                            onClicked: skillDialog.open()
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

                    // Page 1: Master-Detail Apps, Skills & Shortcuts (scales cleanly to 100+ apps)
                    Item {
                        id: shortcutsPage
                        readonly property var activeProf: {
                            var _d = backend.appProfiles
                            return win.currentProfile()
                        }

                        RowLayout {
                            anchors.fill: parent
                            spacing: 0

                            // Left Column: Searchable scrollable App Profiles list
                            Rectangle {
                                Layout.preferredWidth: 215
                                Layout.fillHeight: true
                                color: win.surfaceColor

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 12
                                    spacing: 10

                                    TextField {
                                        id: appSearchField
                                        objectName: "appSearchField"
                                        Layout.fillWidth: true
                                        implicitHeight: 36
                                        placeholderText: qsTr("Search apps...")
                                        onTextChanged: win.profileSearch = text
                                    }

                                    ListView {
                                        id: appProfilesList
                                        objectName: "appProfilesList"
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        clip: true
                                        spacing: 4
                                        model: {
                                            var _d = backend.appProfiles
                                            var _q = win.profileSearch
                                            return win.filteredProfiles()
                                        }
                                        delegate: Rectangle {
                                            required property var modelData
                                            readonly property bool isSel: {
                                                var cur = win.currentProfile()
                                                return cur !== null && cur.app === modelData.app
                                            }
                                            width: ListView.view.width
                                            height: profRow.implicitHeight + 16
                                            radius: theme.radius
                                            color: isSel ? theme.background : (profMouse.containsMouse ? win.borderColor : "transparent")
                                            border.width: isSel ? 1 : 0
                                            border.color: isSel ? theme.accent : "transparent"

                                            MouseArea {
                                                id: profMouse
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: win.selectedProfileApp = modelData.app
                                            }

                                            ColumnLayout {
                                                id: profRow
                                                anchors.fill: parent
                                                anchors.margins: 8
                                                spacing: 2

                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 6

                                                    Label {
                                                        Layout.fillWidth: true
                                                        text: modelData.app
                                                        font.pixelSize: 13
                                                        font.bold: isSel
                                                        color: isSel ? theme.accent : theme.foreground
                                                        elide: Text.ElideRight
                                                    }

                                                    Rectangle {
                                                        visible: modelData.skillAttached
                                                        width: 7
                                                        height: 7
                                                        radius: 4
                                                        color: theme.accent
                                                    }
                                                }

                                                Label {
                                                    Layout.fillWidth: true
                                                    text: {
                                                        var parts = []
                                                        if (modelData.shortcutCount > 0)
                                                            parts.push(modelData.shortcutCount === 1 ? qsTr("1 shortcut") : qsTr("%1 shortcuts").arg(modelData.shortcutCount))
                                                        if (modelData.skillAttached)
                                                            parts.push(qsTr("Skill (%1)").arg(modelData.skillCommands))
                                                        else if (modelData.skillFound)
                                                            parts.push(qsTr("Skill available"))
                                                        return parts.length > 0 ? parts.join(" · ") : qsTr("No shortcuts")
                                                    }
                                                    font.pixelSize: 11
                                                    color: win.mutedColor
                                                    elide: Text.ElideRight
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            Rectangle {
                                Layout.preferredWidth: 1
                                Layout.fillHeight: true
                                color: win.borderColor
                                opacity: 0.7
                            }

                            // Right Column: Selected App Detail (Skill + Shortcuts)
                            Item {
                                Layout.fillWidth: true
                                Layout.fillHeight: true

                                ColumnLayout {
                                    id: detailCol
                                    anchors.fill: parent
                                    anchors.margins: 20
                                    spacing: 14
                                    visible: shortcutsPage.activeProf !== null

                                    // Selected App Header
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 10

                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 2

                                            Label {
                                                Layout.fillWidth: true
                                                text: shortcutsPage.activeProf ? shortcutsPage.activeProf.app : ""
                                                font.pixelSize: 18
                                                font.bold: true
                                                elide: Text.ElideRight
                                            }

                                            Label {
                                                Layout.fillWidth: true
                                                text: {
                                                    var p = shortcutsPage.activeProf
                                                    if (!p) return ""
                                                    var sc = p.shortcutCount === 1 ? qsTr("1 shortcut") : qsTr("%1 shortcuts").arg(p.shortcutCount)
                                                    if (p.skillAttached) return sc + " · " + qsTr("Skill attached")
                                                    if (p.skillFound) return sc + " · " + qsTr("Skill file found")
                                                    return sc
                                                }
                                                font.pixelSize: 12
                                                color: win.mutedColor
                                            }
                                        }

                                        ActionButton {
                                            text: qsTr("+ New Shortcut")
                                            implicitHeight: 34
                                            onClicked: if (shortcutsPage.activeProf) shortcutDialog.openForApp(shortcutsPage.activeProf.app)
                                        }
                                    }

                                    // Per-App Skill Profile Card
                                    Rectangle {
                                        Layout.fillWidth: true
                                        implicitHeight: appSkillCol.implicitHeight + 20
                                        radius: theme.radius
                                        color: win.surfaceColor
                                        border.width: 1
                                        border.color: (shortcutsPage.activeProf && shortcutsPage.activeProf.skillAttached) ? theme.accent : win.borderColor

                                        ColumnLayout {
                                            id: appSkillCol
                                            anchors.fill: parent
                                            anchors.margins: 12
                                            spacing: 6

                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 8

                                                ColumnLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 2

                                                    Label {
                                                        Layout.fillWidth: true
                                                        text: {
                                                            var p = shortcutsPage.activeProf
                                                            if (!p) return ""
                                                            if (p.skillAttached)
                                                                return qsTr("Skill: %1").arg(p.skillName) + " · " + qsTr("%1 commands").arg(p.skillCommands)
                                                            if (p.skillFound)
                                                                return qsTr("Skill file found: %1").arg(p.skillName)
                                                            return qsTr("No SKILL.md attached")
                                                        }
                                                        font.pixelSize: 13
                                                        font.bold: true
                                                        color: (shortcutsPage.activeProf && shortcutsPage.activeProf.skillAttached) ? theme.accent : theme.foreground
                                                        elide: Text.ElideRight
                                                    }

                                                    Label {
                                                        Layout.fillWidth: true
                                                        text: {
                                                            var p = shortcutsPage.activeProf
                                                            if (!p) return ""
                                                            if (p.skillAttached)
                                                                return p.skillPrefixes !== ""
                                                                    ? qsTr("Allowed CLI: %1").arg(p.skillPrefixes)
                                                                    : p.skillPath
                                                            if (p.skillFound)
                                                                return qsTr("%1 commands ready for Voice AI").arg(p.skillCommands)
                                                            return qsTr("Attach a SKILL.md so SI Puck's LLM can run this app's CLI commands.")
                                                        }
                                                        font.pixelSize: 11
                                                        color: win.mutedColor
                                                        elide: Text.ElideRight
                                                    }
                                                }

                                                ActionButton {
                                                    visible: !!(shortcutsPage.activeProf && shortcutsPage.activeProf.skillAttached)
                                                    text: qsTr("Edit Skill")
                                                    implicitHeight: 30
                                                    onClicked: if (shortcutsPage.activeProf) skillEditDialog.openForProfile(shortcutsPage.activeProf)
                                                }

                                                ActionButton {
                                                    visible: !!(shortcutsPage.activeProf && shortcutsPage.activeProf.skillAttached)
                                                    text: qsTr("Detach")
                                                    subtle: true
                                                    implicitHeight: 30
                                                    onClicked: if (shortcutsPage.activeProf) backend.detachSkill(shortcutsPage.activeProf.skillName)
                                                }

                                                ActionButton {
                                                    visible: !!(shortcutsPage.activeProf && shortcutsPage.activeProf.skillFound && !shortcutsPage.activeProf.skillAttached)
                                                    text: qsTr("Attach Skill")
                                                    primary: true
                                                    implicitHeight: 30
                                                    onClicked: if (shortcutsPage.activeProf) backend.attachSkill(shortcutsPage.activeProf.skillPath, shortcutsPage.activeProf.app)
                                                }

                                                ActionButton {
                                                    visible: !!(shortcutsPage.activeProf && !shortcutsPage.activeProf.skillFound && !shortcutsPage.activeProf.skillAttached)
                                                    text: qsTr("Attach Skill")
                                                    subtle: true
                                                    implicitHeight: 30
                                                    onClicked: skillDialog.open()
                                                }
                                            }
                                        }
                                    }

                                    // Shortcuts List for Selected App
                                    Item {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true

                                        ListView {
                                            id: shortcutsList
                                            objectName: "shortcutsList"
                                            anchors.fill: parent
                                            clip: true
                                            spacing: 8
                                            model: shortcutsPage.activeProf ? shortcutsPage.activeProf.shortcuts : []
                                            delegate: Rectangle {
                                                required property var modelData
                                                width: ListView.view.width
                                                height: scRow.implicitHeight + 18
                                                radius: theme.radius
                                                color: win.surfaceColor
                                                border.width: 1
                                                border.color: win.borderColor

                                                RowLayout {
                                                    id: scRow
                                                    anchors.fill: parent
                                                    anchors.margins: 10
                                                    spacing: 8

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
                                                            text: modelData.shortCommand
                                                            font.pixelSize: 12
                                                            color: win.mutedColor
                                                            elide: Text.ElideRight
                                                        }
                                                    }

                                                    ActionButton {
                                                        text: qsTr("Run")
                                                        implicitHeight: 30
                                                        onClicked: backend.runAction("shortcut", modelData.name)
                                                    }

                                                    ActionButton {
                                                        text: qsTr("Edit")
                                                        subtle: true
                                                        implicitHeight: 30
                                                        onClicked: shortcutDialog.openForEdit(modelData)
                                                    }

                                                    ActionButton {
                                                        text: qsTr("Remove")
                                                        subtle: true
                                                        implicitHeight: 30
                                                        onClicked: backend.removeShortcut(modelData.name)
                                                    }
                                                }
                                            }
                                        }

                                        ColumnLayout {
                                            anchors.centerIn: parent
                                            width: Math.min(parent.width - 32, 340)
                                            visible: shortcutsList.count === 0
                                            spacing: 8

                                            Label {
                                                Layout.fillWidth: true
                                                horizontalAlignment: Text.AlignHCenter
                                                text: qsTr("No pinned shortcuts yet")
                                                font.pixelSize: 14
                                                font.bold: true
                                            }

                                            Label {
                                                Layout.fillWidth: true
                                                horizontalAlignment: Text.AlignHCenter
                                                wrapMode: Text.Wrap
                                                text: (shortcutsPage.activeProf && shortcutsPage.activeProf.skillAttached)
                                                    ? qsTr("SI Puck can already run all %1 skill commands by voice, or click + New Shortcut / Edit Skill to pin one.").arg(shortcutsPage.activeProf.skillCommands)
                                                    : qsTr("Click + New Shortcut or press N to add a keyboard shortcut or command for this app.")
                                                font.pixelSize: 12
                                                color: win.mutedColor
                                            }
                                        }
                                    }
                                }

                                Label {
                                    anchors.centerIn: parent
                                    visible: shortcutsPage.activeProf === null
                                    text: qsTr("Press N to add a shortcut or K to attach a skill")
                                    color: win.mutedColor
                                }
                            }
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
        width: Math.min(540, win.width - 48)
        modal: true
        focus: true
        padding: 20
        title: editingName !== "" ? qsTr("Edit Shortcut") : qsTr("New Shortcut")
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.width: 1
            border.color: win.borderColor
            radius: theme.radius
        }

        // 0 = Keyboard Shortcut, 1 = Command
        property string editingName: ""
        property var pendingEdit: null
        property string errorText: ""
        property int scType: 0
        property int appIdx: 0
        property string selectedAppId: ""
        property string selectedAppName: qsTr("Active Window (Any App)")
        property string selectedCategory: "any"
        property var matchedSkill: ({})
        property var appPresets: []
        property bool modCtrl: false
        property bool modSuper: false
        property bool modAlt: false
        property bool modShift: false
        property string keyToken: ""
        property bool recording: false

        function selectAppIndex(idx) {
            var list = backend.installedApps
            if (!list || list.length === 0) return
            if (idx < 0 || idx >= list.length) idx = 0
            appIdx = idx
            var item = list[idx]
            selectedAppId = item.id || ""
            selectedAppName = item.name || ""
            selectedCategory = item.category || "any"
            matchedSkill = backend.findSkillForApp(selectedAppId, selectedAppName.replace(" (Skill)", ""))
            appPresets = backend.presetsForApp(selectedCategory, (matchedSkill && matchedSkill.found) ? matchedSkill.name : "")
            scType = (selectedCategory === "system" || (matchedSkill && matchedSkill.found)) ? 1 : 0
        }

        function applyPreset(preset) {
            scNameField.text = preset.slug || ""
            if (preset.isCommand) {
                scType = 1
                scCmdField.text = preset.command || ""
                return
            }
            scType = 0
            modCtrl = false
            modSuper = false
            modAlt = false
            modShift = false
            var parts = (preset.combo || "").split("+")
            var k = ""
            for (var i = 0; i < parts.length; ++i) {
                var p = parts[i].trim()
                var low = p.toLowerCase()
                if (low === "ctrl") modCtrl = true
                else if (low === "super" || low === "meta" || low === "logo") modSuper = true
                else if (low === "alt") modAlt = true
                else if (low === "shift") modShift = true
                else k = p
            }
            scKeyField.text = k
        }

        function keyNameFromEvent(event) {
            switch (event.key) {
            case Qt.Key_Return:
            case Qt.Key_Enter: return "Enter"
            case Qt.Key_Escape: return "Esc"
            case Qt.Key_Tab:
            case Qt.Key_Backtab: return "Tab"
            case Qt.Key_Space: return "Space"
            case Qt.Key_Backspace: return "Backspace"
            case Qt.Key_Delete: return "Delete"
            case Qt.Key_Up: return "Up"
            case Qt.Key_Down: return "Down"
            case Qt.Key_Left: return "Left"
            case Qt.Key_Right: return "Right"
            case Qt.Key_Home: return "Home"
            case Qt.Key_End: return "End"
            case Qt.Key_PageUp: return "PgUp"
            case Qt.Key_PageDown: return "PgDn"
            default: break
            }
            if (event.key >= Qt.Key_F1 && event.key <= Qt.Key_F12) {
                return "F" + (event.key - Qt.Key_F1 + 1)
            }
            if (event.key >= Qt.Key_A && event.key <= Qt.Key_Z) {
                return String.fromCharCode(event.key)
            }
            if (event.key >= Qt.Key_0 && event.key <= Qt.Key_9) {
                return String.fromCharCode(event.key)
            }
            return ""
        }

        function comboString() {
            var parts = []
            if (modCtrl) parts.push("Ctrl")
            if (modSuper) parts.push("Super")
            if (modAlt) parts.push("Alt")
            if (modShift) parts.push("Shift")
            var k = keyToken.trim()
            if (k !== "") parts.push(k)
            return parts.join("+")
        }

        function comboPreview() {
            var parts = []
            if (modCtrl) parts.push("Ctrl")
            if (modSuper) parts.push("Super")
            if (modAlt) parts.push("Alt")
            if (modShift) parts.push("Shift")
            var k = keyToken.trim()
            if (k !== "") parts.push(k.length === 1 ? k.toUpperCase() : k)
            var prefix = (selectedAppId !== "" && selectedAppId !== "system") ? (selectedAppName + " · ") : ""
            return prefix + parts.join(" + ")
        }

        property string preselectAppName: ""
        property string prefillName: ""
        property string prefillCmd: ""

        function openForApp(appName) {
            pendingEdit = null
            preselectAppName = appName || ""
            prefillName = ""
            prefillCmd = ""
            open()
        }

        function openForPinCommand(appName, slug, cmd) {
            pendingEdit = null
            preselectAppName = appName || ""
            prefillName = slug || ""
            prefillCmd = cmd || ""
            open()
        }

        function openForEdit(scItem) {
            pendingEdit = scItem
            preselectAppName = scItem ? (scItem.app || "") : ""
            prefillName = ""
            prefillCmd = ""
            open()
        }

        function submit() {
            errorText = ""
            var err = backend.saveShortcut(
                editingName,
                scNameField.text,
                scType === 0,
                comboString(),
                scCmdField.text,
                selectedAppId
            )
            if (err !== "") {
                errorText = err
                return
            }
            if (selectedAppName !== "" && selectedAppId !== "") {
                win.selectedProfileApp = selectedAppName.replace(" (Skill)", "")
            }
            close()
        }

        onOpened: {
            errorText = ""
            recording = false
            var targetIdx = 0
            if (preselectAppName !== "") {
                var apps = backend.installedApps
                var needle = preselectAppName.toLowerCase()
                for (var i = 0; i < apps.length; ++i) {
                    var nm = (apps[i].name || "").toLowerCase()
                    var idLow = (apps[i].id || "").toLowerCase()
                    if (nm === needle || nm === needle + " (skill)" || idLow === needle || nm.indexOf(needle) === 0) {
                        targetIdx = i
                        break
                    }
                }
                preselectAppName = ""
            }
            scAppCombo.currentIndex = targetIdx
            selectAppIndex(targetIdx)

            if (pendingEdit !== null) {
                var item = pendingEdit
                pendingEdit = null
                editingName = item.name || ""
                scNameField.text = item.name || ""
                if (item.isHotkey) {
                    scType = 0
                    modCtrl = false
                    modSuper = false
                    modAlt = false
                    modShift = false
                    var parts = (item.combo || "").split("+")
                    var k = ""
                    for (var j = 0; j < parts.length; ++j) {
                        var p = parts[j].trim()
                        var low = p.toLowerCase()
                        if (low === "ctrl") modCtrl = true
                        else if (low === "super" || low === "meta" || low === "logo") modSuper = true
                        else if (low === "alt") modAlt = true
                        else if (low === "shift") modShift = true
                        else k = p
                    }
                    scKeyField.text = k
                    scCmdField.text = ""
                } else {
                    scType = 1
                    scCmdField.text = item.rawCommand || ""
                    scKeyField.text = ""
                }
            } else {
                editingName = ""
                modCtrl = true
                modSuper = false
                modAlt = false
                modShift = false
                keyToken = ""
                scNameField.text = prefillName
                scKeyField.text = ""
                scCmdField.text = prefillCmd
                if (prefillCmd !== "") {
                    scType = 1
                }
                prefillName = ""
                prefillCmd = ""
            }
            scNameField.forceActiveFocus()
        }
        onClosed: {
            recording = false
            editingName = ""
            errorText = ""
        }

        ColumnLayout {
            width: parent.width
            spacing: 10
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            // Step 1: Pick App
            Label {
                text: qsTr("App")
                font.pixelSize: 12
                color: win.mutedColor
            }

            ComboBox {
                id: scAppCombo
                objectName: "scAppCombo"
                Layout.fillWidth: true
                implicitHeight: 40
                model: backend.installedApps
                textRole: "name"
                onActivated: function(index) { shortcutDialog.selectAppIndex(index) }
            }

            // Auto-detected SKILL.md banner for the chosen app
            Rectangle {
                Layout.fillWidth: true
                visible: !!(shortcutDialog.matchedSkill && shortcutDialog.matchedSkill.found)
                implicitHeight: detectedRow.implicitHeight + 14
                radius: theme.radius
                color: win.surfaceColor
                border.width: 1
                border.color: theme.accent

                RowLayout {
                    id: detectedRow
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 10

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1

                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Skill file found: %1").arg(shortcutDialog.matchedSkill.name || "")
                            font.pixelSize: 12
                            font.bold: true
                            color: theme.accent
                            elide: Text.ElideRight
                        }

                        Label {
                            Layout.fillWidth: true
                            text: qsTr("%1 commands ready for Voice AI").arg(shortcutDialog.matchedSkill.commandCount || 0)
                            font.pixelSize: 11
                            color: win.mutedColor
                            elide: Text.ElideRight
                        }
                    }

                    ActionButton {
                        text: shortcutDialog.matchedSkill.attached ? qsTr("Attached") : qsTr("Attach Skill")
                        primary: !shortcutDialog.matchedSkill.attached
                        subtle: !!shortcutDialog.matchedSkill.attached
                        implicitHeight: 28
                        onClicked: {
                            if (!shortcutDialog.matchedSkill.attached) {
                                if (backend.attachSkill(shortcutDialog.matchedSkill.path, shortcutDialog.matchedSkill.app)) {
                                    shortcutDialog.matchedSkill = backend.findSkillForApp(
                                        shortcutDialog.selectedAppId, shortcutDialog.selectedAppName.replace(" (Skill)", ""))
                                }
                            }
                        }
                    }
                }
            }

            // Clear status row when selected app has no auto-detected SKILL.md
            RowLayout {
                Layout.fillWidth: true
                visible: shortcutDialog.selectedAppId !== ""
                         && shortcutDialog.selectedAppId !== "system"
                         && !(shortcutDialog.matchedSkill && shortcutDialog.matchedSkill.found)
                spacing: 8

                Label {
                    Layout.fillWidth: true
                    text: qsTr("No SKILL.md detected for %1").arg(shortcutDialog.selectedAppName)
                    font.pixelSize: 12
                    color: win.mutedColor
                    elide: Text.ElideRight
                }

                ActionButton {
                    text: qsTr("Attach custom...")
                    subtle: true
                    implicitHeight: 26
                    leftPadding: 8
                    rightPadding: 8
                    onClicked: skillDialog.open()
                }
            }

            // Step 2: Suggested shortcuts for the selected app (1-click fill)
            Label {
                text: qsTr("Suggested shortcuts")
                font.pixelSize: 12
                color: win.mutedColor
            }

            Flow {
                Layout.fillWidth: true
                spacing: 6

                Repeater {
                    model: shortcutDialog.appPresets
                    delegate: Button {
                        id: presetBtn
                        required property var modelData
                        implicitHeight: 30
                        leftPadding: 10
                        rightPadding: 10
                        focusPolicy: Qt.NoFocus
                        onClicked: shortcutDialog.applyPreset(modelData)
                        background: Rectangle {
                            radius: theme.radius
                            color: presetBtn.hovered ? win.borderColor : win.surfaceColor
                            border.width: 1
                            border.color: scNameField.text === modelData.slug ? theme.accent : win.borderColor
                        }
                        contentItem: Row {
                            spacing: 6
                            Label {
                                text: modelData.label
                                font.pixelSize: 12
                                font.weight: Font.Medium
                                color: theme.foreground
                                anchors.verticalCenter: parent.verticalCenter
                            }
                            Label {
                                text: modelData.badge
                                font.pixelSize: 11
                                color: theme.accent
                                anchors.verticalCenter: parent.verticalCenter
                            }
                        }
                    }
                }
            }

            // Step 3: Name + Type
            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                TextField {
                    id: scNameField
                    objectName: "scNameField"
                    Layout.fillWidth: true
                    implicitHeight: 40
                    focus: true
                    placeholderText: qsTr("Voice name (e.g. new_tab, mute_mic)")
                    onAccepted: {
                        if (shortcutDialog.scType === 0) scKeyField.forceActiveFocus()
                        else scCmdField.forceActiveFocus()
                    }
                }

                ActionButton {
                    objectName: "scTypeKeyBtn"
                    implicitHeight: 40
                    text: qsTr("Keys")
                    primary: shortcutDialog.scType === 0
                    onClicked: {
                        shortcutDialog.scType = 0
                        shortcutDialog.recording = false
                    }
                }

                ActionButton {
                    objectName: "scTypeCmdBtn"
                    implicitHeight: 40
                    text: qsTr("Command")
                    primary: shortcutDialog.scType === 1
                    onClicked: {
                        shortcutDialog.scType = 1
                        shortcutDialog.recording = false
                        scCmdField.forceActiveFocus()
                    }
                }
            }

            // Keyboard Shortcut builder
            ColumnLayout {
                Layout.fillWidth: true
                visible: shortcutDialog.scType === 0
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    ActionButton {
                        objectName: "modCtrlBtn"
                        Layout.fillWidth: true
                        implicitHeight: 32
                        text: "Ctrl"
                        primary: shortcutDialog.modCtrl
                        onClicked: shortcutDialog.modCtrl = !shortcutDialog.modCtrl
                    }
                    ActionButton {
                        objectName: "modSuperBtn"
                        Layout.fillWidth: true
                        implicitHeight: 32
                        text: "Super"
                        primary: shortcutDialog.modSuper
                        onClicked: shortcutDialog.modSuper = !shortcutDialog.modSuper
                    }
                    ActionButton {
                        objectName: "modAltBtn"
                        Layout.fillWidth: true
                        implicitHeight: 32
                        text: "Alt"
                        primary: shortcutDialog.modAlt
                        onClicked: shortcutDialog.modAlt = !shortcutDialog.modAlt
                    }
                    ActionButton {
                        objectName: "modShiftBtn"
                        Layout.fillWidth: true
                        implicitHeight: 32
                        text: "Shift"
                        primary: shortcutDialog.modShift
                        onClicked: shortcutDialog.modShift = !shortcutDialog.modShift
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    TextField {
                        id: scKeyField
                        objectName: "scKeyField"
                        Layout.fillWidth: true
                        implicitHeight: 40
                        placeholderText: qsTr("Key (e.g. T, M, Enter, F5)")
                        onTextChanged: { shortcutDialog.keyToken = text.trim(); shortcutDialog.errorText = "" }
                        onAccepted: shortcutDialog.submit()
                    }

                    ActionButton {
                        id: recordBtn
                        objectName: "scRecordBtn"
                        implicitHeight: 40
                        text: shortcutDialog.recording ? qsTr("Press keys...") : qsTr("Record")
                        primary: shortcutDialog.recording
                        onClicked: {
                            shortcutDialog.recording = !shortcutDialog.recording
                            if (shortcutDialog.recording) {
                                keyCaptureItem.forceActiveFocus()
                            }
                        }
                    }
                }

                // Invisible focus target for live physical key combo capture
                Item {
                    id: keyCaptureItem
                    width: 0
                    height: 0
                    focus: shortcutDialog.recording
                    Keys.onPressed: function(event) {
                        if (!shortcutDialog.recording) return
                        if (event.key === Qt.Key_Control || event.key === Qt.Key_Shift
                            || event.key === Qt.Key_Alt || event.key === Qt.Key_Meta
                            || event.key === Qt.Key_Super_L || event.key === Qt.Key_Super_R) {
                            event.accepted = true
                            return
                        }
                        var keyName = shortcutDialog.keyNameFromEvent(event)
                        if (keyName !== "") {
                            shortcutDialog.modCtrl = !!(event.modifiers & Qt.ControlModifier)
                            shortcutDialog.modSuper = !!(event.modifiers & Qt.MetaModifier)
                            shortcutDialog.modAlt = !!(event.modifiers & Qt.AltModifier)
                            shortcutDialog.modShift = !!(event.modifiers & Qt.ShiftModifier)
                            scKeyField.text = keyName
                            shortcutDialog.recording = false
                            event.accepted = true
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 36
                    radius: theme.radius
                    color: win.surfaceColor
                    border.width: 1
                    border.color: win.borderColor

                    Label {
                        objectName: "scPreviewLabel"
                        anchors.centerIn: parent
                        text: shortcutDialog.keyToken !== ""
                            ? shortcutDialog.comboPreview()
                            : qsTr("Click a suggested shortcut above, or pick modifiers + key")
                        font.pixelSize: 13
                        font.bold: shortcutDialog.keyToken !== ""
                        color: shortcutDialog.keyToken !== "" ? theme.accent : win.mutedColor
                    }
                }
            }

            // CLI Command builder
            ColumnLayout {
                Layout.fillWidth: true
                visible: shortcutDialog.scType === 1
                spacing: 8

                TextField {
                    id: scCmdField
                    objectName: "scCmdField"
                    Layout.fillWidth: true
                    implicitHeight: 40
                    placeholderText: qsTr("Command (e.g. omarchy launch terminal)")
                    onTextChanged: shortcutDialog.errorText = ""
                    onAccepted: shortcutDialog.submit()
                }
            }

            Label {
                objectName: "scErrorLabel"
                Layout.fillWidth: true
                visible: shortcutDialog.errorText !== ""
                text: shortcutDialog.errorText
                font.pixelSize: 12
                color: theme.colors.red || theme.accent
                wrapMode: Text.Wrap
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 4
                spacing: 8

                Item { Layout.fillWidth: true }

                ActionButton {
                    text: qsTr("Cancel")
                    subtle: true
                    implicitHeight: 36
                    onClicked: shortcutDialog.close()
                }

                ActionButton {
                    objectName: "scSaveBtn"
                    text: shortcutDialog.editingName !== "" ? qsTr("Save Changes") : qsTr("Save Shortcut")
                    primary: true
                    implicitHeight: 36
                    onClicked: shortcutDialog.submit()
                }
            }
        }
    }

    Dialog {
        id: skillEditDialog
        objectName: "skillEditDialog"
        anchors.centerIn: Overlay.overlay
        width: Math.min(580, win.width - 48)
        modal: true
        focus: true
        padding: 20
        title: qsTr("Edit Skill")
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.width: 1
            border.color: win.borderColor
            radius: theme.radius
        }

        property string skillOrigName: ""
        property string skillErrText: ""
        property string cmdSearch: ""
        property var allCommands: []

        function openForProfile(prof) {
            skillOrigName = prof.skillName || ""
            skillErrText = ""
            cmdSearch = ""
            skillAppField.text = prof.app || ""
            skillPathField.text = prof.skillPath || ""
            skillPrefixesField.text = prof.skillPrefixes || ""
            skillCmdFilter.text = ""
            allCommands = prof.skillCommandList || []
            open()
        }

        function filteredCommands() {
            var q = cmdSearch.trim().toLowerCase()
            if (q === "") return allCommands
            var out = []
            for (var i = 0; i < allCommands.length; ++i) {
                var c = allCommands[i]
                if ((c.cmd || "").toLowerCase().indexOf(q) >= 0
                    || (c.desc || "").toLowerCase().indexOf(q) >= 0) {
                    out.push(c)
                }
            }
            return out
        }

        function saveSkill() {
            skillErrText = ""
            var err = backend.updateSkill(
                skillOrigName,
                skillPathField.text,
                skillAppField.text,
                skillPrefixesField.text
            )
            if (err !== "") {
                skillErrText = err
                return
            }
            win.selectedProfileApp = skillAppField.text.trim()
            close()
        }

        ColumnLayout {
            width: parent.width
            spacing: 10
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    Label { text: qsTr("App name"); font.pixelSize: 12; color: win.mutedColor }
                    TextField {
                        id: skillAppField
                        objectName: "skillAppField"
                        Layout.fillWidth: true
                        implicitHeight: 38
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    Label { text: qsTr("Allowed CLI prefixes"); font.pixelSize: 12; color: win.mutedColor }
                    TextField {
                        id: skillPrefixesField
                        objectName: "skillPrefixesField"
                        Layout.fillWidth: true
                        implicitHeight: 38
                        placeholderText: qsTr("e.g. omarchy-shell uber-notebook")
                    }
                }
            }

            Label { text: qsTr("SKILL.md file path"); font.pixelSize: 12; color: win.mutedColor }
            TextField {
                id: skillPathField
                objectName: "skillPathField"
                Layout.fillWidth: true
                implicitHeight: 38
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Parsed commands (%1)").arg(skillEditDialog.allCommands.length)
                    font.pixelSize: 12
                    color: win.mutedColor
                }
                TextField {
                    id: skillCmdFilter
                    Layout.preferredWidth: 210
                    implicitHeight: 32
                    placeholderText: qsTr("Filter commands...")
                    onTextChanged: skillEditDialog.cmdSearch = text
                }
            }

            ListView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(200, Math.max(76, contentHeight))
                clip: true
                spacing: 5
                model: {
                    var _q = skillEditDialog.cmdSearch
                    var _a = skillEditDialog.allCommands
                    return skillEditDialog.filteredCommands()
                }
                delegate: Rectangle {
                    required property var modelData
                    readonly property bool hasArgs: (modelData.cmd || "").indexOf("<") >= 0 || (modelData.cmd || "").indexOf("[") >= 0
                    width: ListView.view.width
                    height: cmdRow.implicitHeight + 12
                    radius: theme.radius
                    color: win.surfaceColor
                    border.width: 1
                    border.color: win.borderColor

                    RowLayout {
                        id: cmdRow
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 8

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1
                            Label {
                                Layout.fillWidth: true
                                text: modelData.cmd
                                font.pixelSize: 12
                                font.bold: true
                                elide: Text.ElideRight
                            }
                            Label {
                                Layout.fillWidth: true
                                visible: (modelData.desc || "") !== ""
                                text: modelData.desc
                                font.pixelSize: 11
                                color: win.mutedColor
                                elide: Text.ElideRight
                            }
                        }

                        ActionButton {
                            text: qsTr("Pin")
                            subtle: true
                            implicitHeight: 26
                            leftPadding: 8
                            rightPadding: 8
                            onClicked: {
                                var toks = (modelData.cmd || "").split(" ")
                                var slug = toks.length > 0 ? toks[toks.length - 1] : skillEditDialog.skillOrigName
                                skillEditDialog.close()
                                shortcutDialog.openForPinCommand(skillAppField.text, slug, modelData.cmd)
                            }
                        }

                        ActionButton {
                            visible: !hasArgs
                            text: qsTr("Run")
                            implicitHeight: 26
                            leftPadding: 8
                            rightPadding: 8
                            onClicked: backend.runAction("skill", "run " + skillEditDialog.skillOrigName + " " + modelData.cmd)
                        }
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                visible: skillEditDialog.skillErrText !== ""
                text: skillEditDialog.skillErrText
                font.pixelSize: 12
                color: theme.colors.red || theme.accent
                wrapMode: Text.Wrap
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 4
                spacing: 8

                ActionButton {
                    text: qsTr("Detach")
                    subtle: true
                    implicitHeight: 36
                    onClicked: {
                        backend.detachSkill(skillEditDialog.skillOrigName)
                        skillEditDialog.close()
                    }
                }

                Item { Layout.fillWidth: true }

                ActionButton {
                    text: qsTr("Cancel")
                    subtle: true
                    implicitHeight: 36
                    onClicked: skillEditDialog.close()
                }

                ActionButton {
                    text: qsTr("Save Skill")
                    primary: true
                    implicitHeight: 36
                    onClicked: skillEditDialog.saveSkill()
                }
            }
        }
    }

    Dialog {
        id: skillDialog
        objectName: "skillDialog"
        anchors.centerIn: Overlay.overlay
        width: Math.min(540, win.width - 48)
        modal: true
        focus: true
        padding: 20
        title: qsTr("Attach App Skill")
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.width: 1
            border.color: win.borderColor
            radius: theme.radius
        }
        standardButtons: Dialog.Close
        onOpened: {
            backend.refreshAvailableSkills()
            customSkillPathField.text = ""
        }

        ColumnLayout {
            width: parent.width
            spacing: 10
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                Layout.fillWidth: true
                text: qsTr("Attach a SKILL.md file so SI Puck can discover its CLI commands and run them safely.")
                font.pixelSize: 12
                color: win.mutedColor
                wrapMode: Text.Wrap
            }

            ListView {
                id: availSkillsList
                objectName: "availSkillsList"
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(240, Math.max(88, contentHeight))
                clip: true
                spacing: 6
                model: backend.availableSkills
                delegate: Rectangle {
                    required property var modelData
                    width: ListView.view.width
                    height: skRow.implicitHeight + 16
                    radius: theme.radius
                    color: win.surfaceColor
                    border.width: 1
                    border.color: modelData.attached ? theme.accent : win.borderColor

                    RowLayout {
                        id: skRow
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 10

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            Label {
                                Layout.fillWidth: true
                                text: modelData.app + " (" + modelData.name + ")"
                                font.pixelSize: 13
                                font.bold: true
                                elide: Text.ElideRight
                            }

                            Label {
                                Layout.fillWidth: true
                                text: (modelData.prefixes !== "" ? modelData.prefixes + " · " : "")
                                      + qsTr("%1 commands").arg(modelData.commandCount)
                                font.pixelSize: 11
                                color: win.mutedColor
                                elide: Text.ElideRight
                            }
                        }

                        ActionButton {
                            text: modelData.attached ? qsTr("Detach") : qsTr("Attach")
                            primary: !modelData.attached
                            subtle: modelData.attached
                            implicitHeight: 30
                            onClicked: {
                                if (modelData.attached) {
                                    backend.detachSkill(modelData.name)
                                } else if (backend.attachSkill(modelData.path, modelData.app)) {
                                    win.selectedProfileApp = modelData.app
                                }
                            }
                        }
                    }
                }
            }

            Label {
                text: qsTr("Or attach a custom SKILL.md path")
                font.pixelSize: 12
                color: win.mutedColor
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                TextField {
                    id: customSkillPathField
                    objectName: "customSkillPathField"
                    Layout.fillWidth: true
                    implicitHeight: 40
                    placeholderText: qsTr("e.g. ~/.agents/skills/program-guide/SKILL.md")
                    onAccepted: {
                        if (backend.attachSkill(text)) {
                            text = ""
                        }
                    }
                }

                ActionButton {
                    text: qsTr("Attach")
                    primary: true
                    implicitHeight: 40
                    onClicked: {
                        if (backend.attachSkill(customSkillPathField.text)) {
                            customSkillPathField.text = ""
                        }
                    }
                }
            }
        }
    }

    Dialog {
        id: nameDialog
        objectName: "nameDialog"
        anchors.centerIn: Overlay.overlay
        width: Math.min(400, win.width - 48)
        modal: true
        focus: true
        padding: 20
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

        ColumnLayout {
            width: parent.width
            spacing: 8
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            TextField {
                id: machineNameField
                objectName: "machineNameField"
                Layout.fillWidth: true
                implicitHeight: 42
                focus: true
                placeholderText: qsTr("e.g. Main, Hermes, Lenovo")
                onAccepted: nameDialog.accept()
            }
        }
    }

    Dialog {
        id: puckIpDialog
        objectName: "puckIpDialog"
        anchors.centerIn: Overlay.overlay
        width: Math.min(400, win.width - 48)
        modal: true
        focus: true
        padding: 20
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

        ColumnLayout {
            width: parent.width
            spacing: 8
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            TextField {
                id: puckIpField
                objectName: "puckIpField"
                Layout.fillWidth: true
                implicitHeight: 42
                focus: true
                placeholderText: qsTr("e.g. 192.168.1.134")
                onAccepted: puckIpDialog.accept()
            }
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
                    { keys: "Ctrl+Shift+S", action: qsTr("Start or stop the bridge") },
                    { keys: "Ctrl+R", action: qsTr("Restart the bridge service") },
                    { keys: "E", action: qsTr("Rename this machine") },
                    { keys: "U", action: qsTr("Copy bridge URL") },
                    { keys: "C", action: qsTr("Copy bridge secret") },
                    { keys: "R", action: qsTr("Rotate bridge secret") },
                    { keys: "N", action: qsTr("Add a shortcut") },
                    { keys: "K", action: qsTr("Attach a skill file") },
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
