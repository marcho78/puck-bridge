import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1060
    height: 700
    minimumWidth: 820
    minimumHeight: 540
    visible: true
    title: "Puck"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft

    // 0 = Activity, 1 = Apps & Skills (default), 2 = Connection
    property int mode: 1
    property string selectedProfileApp: ""
    property string profileSearch: ""
    readonly property bool typing: shortcutDialog.opened || skillDialog.opened || skillEditDialog.opened || puckIpDialog.opened || nameDialog.opened

    // Apple macOS + Material 3 tonal surface tokens derived live from the active Omarchy theme.
    // Guaranteed readable contrast and clean rounding even on zero-radius dark themes.
    readonly property int cardRadius: Math.max(theme.radius, 12)
    readonly property int ctrlRadius: Math.max(theme.radius, 8)
    readonly property color railColor: Qt.tint(theme.background, Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.03 : 0.03))
    readonly property color surfaceColor: Qt.tint(theme.background, Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.045 : 0.055))
    readonly property color surfaceRaised: Qt.tint(theme.background, Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.07 : 0.09))
    readonly property color hoverColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.06 : 0.075)
    readonly property color hairlineColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.12 : 0.09)
    readonly property color accentTint: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, theme.light ? 0.14 : 0.16)
    readonly property color secondaryText: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.72)
    readonly property color tertiaryText: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.50)
    readonly property color dangerColor: theme.colors.red || "#ff453a"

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

    // Material 3 / macOS Button hierarchy: primary (filled), tonal (soft accent), secondary (outlined/filled), subtle (ghost)
    component ActionButton: AbstractButton {
        id: ctrl
        property bool primary: false
        property bool tonal: false
        property bool subtle: false
        property bool danger: false
        implicitHeight: 34
        topInset: 0
        bottomInset: 0
        leftInset: 0
        rightInset: 0
        topPadding: 0
        bottomPadding: 0
        leftPadding: 14
        rightPadding: 14
        hoverEnabled: true
        focusPolicy: Qt.NoFocus
        background: Rectangle {
            radius: win.ctrlRadius
            color: ctrl.primary
                ? theme.accent
                : (ctrl.tonal
                    ? (ctrl.hovered ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.24) : win.accentTint)
                    : (ctrl.subtle
                        ? (ctrl.hovered ? win.hoverColor : "transparent")
                        : (ctrl.hovered ? win.surfaceRaised : win.surfaceColor)))
            border.width: (ctrl.primary || ctrl.tonal || ctrl.subtle) ? 0 : 1
            border.color: win.hairlineColor
            opacity: ctrl.down ? 0.80 : 1.0
        }
        contentItem: Label {
            text: ctrl.text
            font.pixelSize: 13
            font.weight: (ctrl.primary || ctrl.tonal) ? Font.DemiBold : Font.Medium
            color: ctrl.primary
                ? theme.accentForeground
                : (ctrl.tonal
                    ? theme.accent
                    : (ctrl.danger ? win.dangerColor : theme.foreground))
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
    }

    // Clean Navigation Rail Item (Material 3 Drawer / macOS Sidebar)
    component NavItem: AbstractButton {
        id: navBtn
        property bool active: false
        property string badge: ""
        Layout.fillWidth: true
        implicitHeight: 38
        topInset: 0
        bottomInset: 0
        leftInset: 0
        rightInset: 0
        topPadding: 0
        bottomPadding: 0
        leftPadding: 12
        rightPadding: 10
        hoverEnabled: true
        focusPolicy: Qt.NoFocus
        background: Rectangle {
            radius: win.ctrlRadius
            color: navBtn.active ? win.accentTint : (navBtn.hovered ? win.hoverColor : "transparent")
        }
        contentItem: RowLayout {
            spacing: 8
            Label {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                text: navBtn.text
                font.pixelSize: 13
                font.weight: navBtn.active ? Font.DemiBold : Font.Medium
                color: navBtn.active ? theme.accent : theme.foreground
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }
            Rectangle {
                visible: navBtn.badge !== ""
                Layout.alignment: Qt.AlignVCenter
                implicitWidth: Math.max(22, badgeLbl.implicitWidth + 10)
                implicitHeight: 20
                radius: 10
                color: navBtn.active ? theme.accent : win.surfaceRaised
                Label {
                    id: badgeLbl
                    anchors.centerIn: parent
                    text: navBtn.badge
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                    color: navBtn.active ? theme.accentForeground : win.secondaryText
                }
            }
        }
    }

    // Clean Inset Grouped Card (Apple Settings / Material 3 Surface Container)
    component InsetCard: Rectangle {
        radius: win.cardRadius
        color: win.surfaceColor
        border.width: 1
        border.color: win.hairlineColor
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
    Shortcut { sequence: "N"; enabled: !win.typing; onActivated: shortcutDialog.openForApp("") }
    Shortcut { sequence: "K"; enabled: !win.typing; onActivated: skillDialog.open() }
    Shortcut { sequence: "1"; enabled: !win.typing; onActivated: win.mode = 0 }
    Shortcut { sequence: "2"; enabled: !win.typing; onActivated: win.mode = 1 }
    Shortcut { sequence: "3"; enabled: !win.typing; onActivated: win.mode = 2 }

    RowLayout {
        anchors.fill: parent
        spacing: 0
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        // Single Clean Left Navigation Rail (macOS Settings / Material 3 Navigation Drawer)
        Rectangle {
            Layout.preferredWidth: 224
            Layout.fillHeight: true
            color: win.railColor

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 14
                spacing: 4

                // Brand Header
                RowLayout {
                    Layout.fillWidth: true
                    Layout.bottomMargin: 14
                    Layout.leftMargin: 4
                    spacing: 10

                    Rectangle {
                        width: 32
                        height: 32
                        radius: 16
                        color: win.surfaceRaised
                        border.width: 1
                        border.color: backend.running ? theme.accent : win.hairlineColor

                        Row {
                            anchors.centerIn: parent
                            spacing: 4
                            Rectangle {
                                width: 4
                                height: 9
                                radius: 2
                                color: backend.running ? theme.accent : win.secondaryText
                            }
                            Rectangle {
                                width: 4
                                height: 9
                                radius: 2
                                color: backend.running ? theme.accent : win.secondaryText
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1

                        Label {
                            Layout.fillWidth: true
                            text: "Puck"
                            font.pixelSize: 16
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }

                        Label {
                            objectName: "machineNameLabel"
                            Layout.fillWidth: true
                            text: backend.machineName
                            font.pixelSize: 12
                            color: win.secondaryText
                            elide: Text.ElideRight
                        }
                    }
                }

                Label {
                    Layout.leftMargin: 10
                    Layout.bottomMargin: 4
                    text: qsTr("WORKSPACE")
                    font.pixelSize: 10
                    font.weight: Font.DemiBold
                    font.letterSpacing: 1
                    color: win.tertiaryText
                }

                NavItem {
                    id: shortcutsTab
                    objectName: "shortcutsTab"
                    text: qsTr("Apps & Skills")
                    active: win.mode === 1
                    badge: backend.appProfiles.length > 0 ? String(backend.appProfiles.length) : ""
                    onClicked: win.mode = 1
                }

                NavItem {
                    id: activityTab
                    objectName: "activityTab"
                    text: qsTr("Activity")
                    active: win.mode === 0
                    badge: backend.requestCount > 0 ? String(backend.requestCount) : ""
                    onClicked: win.mode = 0
                }

                NavItem {
                    id: connectionTab
                    objectName: "connectionTab"
                    text: qsTr("Connection")
                    active: win.mode === 2
                    onClicked: win.mode = 2
                }

                Item { Layout.fillHeight: true }

                // Compact Status & Quick Restart Footer
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: footCol.implicitHeight + 16
                    radius: win.ctrlRadius
                    color: win.surfaceColor
                    border.width: 1
                    border.color: win.hairlineColor

                    ColumnLayout {
                        id: footCol
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 8

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 7

                            Rectangle {
                                width: 8
                                height: 8
                                radius: 4
                                color: backend.running ? theme.accent : win.tertiaryText
                            }

                            Label {
                                objectName: "statusLabel"
                                Layout.fillWidth: true
                                text: backend.backgroundRunning
                                    ? qsTr("Service · :%1").arg(backend.port)
                                    : (backend.running
                                        ? qsTr("Listening · :%1").arg(backend.port)
                                        : qsTr("Stopped"))
                                font.pixelSize: 12
                                font.weight: Font.Medium
                                color: backend.running ? theme.foreground : win.secondaryText
                                elide: Text.ElideRight
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            visible: backend.statusError !== ""
                            text: backend.statusError
                            color: win.dangerColor
                            wrapMode: Text.Wrap
                            font.pixelSize: 11
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            ActionButton {
                                id: toggleButton
                                objectName: "toggleButton"
                                Layout.fillWidth: true
                                implicitHeight: 28
                                leftPadding: 8
                                rightPadding: 8
                                subtle: backend.running
                                tonal: !backend.running
                                text: backend.running ? qsTr("Stop") : qsTr("Start")
                                onClicked: backend.toggleServer()
                            }

                            ActionButton {
                                id: restartButton
                                objectName: "restartButton"
                                Layout.fillWidth: true
                                implicitHeight: 28
                                leftPadding: 8
                                rightPadding: 8
                                subtle: true
                                text: qsTr("Restart")
                                onClicked: backend.restartBridge()
                            }
                        }
                    }
                }

                Label {
                    Layout.topMargin: 6
                    Layout.leftMargin: 6
                    text: qsTr("Press ? for shortcuts")
                    font.pixelSize: 11
                    color: win.tertiaryText
                }
            }
        }

        // Hairline Rail Divider
        Rectangle {
            Layout.preferredWidth: 1
            Layout.fillHeight: true
            color: win.hairlineColor
        }

        // Main Content Canvas
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: win.mode

            // =====================================================================
            // PAGE 0: ACTIVITY FEED
            // =====================================================================
            Item {
                Item {
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: Math.min(parent.width - 56, 780)

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.topMargin: 28
                        anchors.bottomMargin: 24
                        spacing: 18

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 3

                                Label {
                                    text: qsTr("Activity")
                                    font.pixelSize: 22
                                    font.weight: Font.DemiBold
                                }
                                Label {
                                    text: qsTr("Live commands received from Puck OS over your local network.")
                                    font.pixelSize: 13
                                    color: win.secondaryText
                                }
                            }

                            ActionButton {
                                visible: backend.activity.length > 0
                                text: qsTr("Clear")
                                subtle: true
                                onClicked: backend.clearActivity()
                            }
                        }

                        InsetCard {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true

                            ListView {
                                id: activityList
                                objectName: "activityList"
                                anchors.fill: parent
                                clip: true
                                model: backend.activity
                                delegate: Item {
                                    required property var modelData
                                    required property int index
                                    width: ListView.view.width
                                    height: actRow.implicitHeight + 24

                                    Rectangle {
                                        visible: index > 0
                                        anchors.top: parent.top
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.leftMargin: 16
                                        anchors.rightMargin: 16
                                        height: 1
                                        color: win.hairlineColor
                                    }

                                    RowLayout {
                                        id: actRow
                                        anchors.fill: parent
                                        anchors.leftMargin: 16
                                        anchors.rightMargin: 16
                                        anchors.topMargin: 12
                                        anchors.bottomMargin: 12
                                        spacing: 12

                                        Rectangle {
                                            width: 8
                                            height: 8
                                            radius: 4
                                            color: modelData.ok ? theme.accent : win.dangerColor
                                        }

                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 2

                                            Label {
                                                Layout.fillWidth: true
                                                text: modelData.action + (modelData.arg ? " · " + modelData.arg : "")
                                                font.pixelSize: 13
                                                font.weight: Font.DemiBold
                                                elide: Text.ElideRight
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                text: modelData.message + " · " + modelData.source
                                                font.pixelSize: 12
                                                color: win.secondaryText
                                                elide: Text.ElideRight
                                            }
                                        }

                                        Label {
                                            text: modelData.time
                                            font.pixelSize: 11
                                            color: win.tertiaryText
                                        }
                                    }
                                }
                            }

                            ColumnLayout {
                                anchors.centerIn: parent
                                width: Math.min(parent.width - 64, 380)
                                visible: activityList.count === 0
                                spacing: 8

                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    text: qsTr("No activity yet")
                                    font.pixelSize: 16
                                    font.weight: Font.DemiBold
                                }
                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    wrapMode: Text.Wrap
                                    text: qsTr("Voice actions sent from SI Puck to this computer will appear here in real time.")
                                    font.pixelSize: 13
                                    color: win.secondaryText
                                }
                            }
                        }
                    }
                }
            }

            // =====================================================================
            // PAGE 1: APPS & SKILLS (Master-Detail, Constrained Readable Width)
            // =====================================================================
            Item {
                id: shortcutsPage
                readonly property var activeProf: {
                    var _d = backend.appProfiles
                    return win.currentProfile()
                }

                Item {
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: Math.min(parent.width - 56, 940)

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.topMargin: 28
                        anchors.bottomMargin: 24
                        spacing: 18

                        // Single Page Header (ONE primary button — ZERO duplicate actions)
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 3

                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Apps & Skills")
                                    font.pixelSize: 22
                                    font.weight: Font.DemiBold
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Organize keyboard shortcuts and SKILL.md capabilities by application.")
                                    font.pixelSize: 13
                                    color: win.secondaryText
                                    elide: Text.ElideRight
                                }
                            }

                            ActionButton {
                                id: attachSkillButton
                                objectName: "attachSkillButton"
                                text: qsTr("Attach Skill")
                                onClicked: skillDialog.open()
                            }

                            ActionButton {
                                id: addShortcutButton
                                objectName: "addShortcutButton"
                                text: qsTr("New Shortcut")
                                primary: true
                                onClicked: shortcutDialog.openForCurrent()
                            }
                        }

                        // Clean 2-Column Master-Detail Workspace inside constrained width
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            spacing: 16

                            // Left: Scrollable App Profiles List (scales cleanly to 100+ apps)
                            InsetCard {
                                Layout.preferredWidth: 230
                                Layout.fillHeight: true

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 8

                                    TextField {
                                        id: appSearchField
                                        objectName: "appSearchField"
                                        Layout.fillWidth: true
                                        implicitHeight: 36
                                        placeholderText: qsTr("Filter apps...")
                                        onTextChanged: win.profileSearch = text
                                    }

                                    ListView {
                                        id: appProfilesList
                                        objectName: "appProfilesList"
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        clip: true
                                        spacing: 2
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
                                            height: profRow.implicitHeight + 14
                                            radius: win.ctrlRadius
                                            color: isSel ? win.accentTint : (profMouse.containsMouse ? win.hoverColor : "transparent")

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
                                                anchors.leftMargin: 10
                                                anchors.rightMargin: 10
                                                anchors.topMargin: 7
                                                anchors.bottomMargin: 7
                                                spacing: 2

                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 6

                                                    Label {
                                                        Layout.fillWidth: true
                                                        text: modelData.app
                                                        font.pixelSize: 13
                                                        font.weight: isSel ? Font.DemiBold : Font.Medium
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
                                                            parts.push(modelData.shortcutCount === 1
                                                                ? qsTr("1 shortcut")
                                                                : qsTr("%1 shortcuts").arg(modelData.shortcutCount))
                                                        if (modelData.skillAttached)
                                                            parts.push(qsTr("Skill (%1)").arg(modelData.skillCommands))
                                                        else if (modelData.skillFound)
                                                            parts.push(qsTr("Skill available"))
                                                        return parts.length > 0 ? parts.join(" · ") : qsTr("No shortcuts")
                                                    }
                                                    font.pixelSize: 11
                                                    color: win.secondaryText
                                                    elide: Text.ElideRight
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            // Right: Selected App Detail (Skill Card + Inset Grouped Shortcuts List)
                            Item {
                                Layout.fillWidth: true
                                Layout.fillHeight: true

                                ColumnLayout {
                                    anchors.fill: parent
                                    spacing: 14
                                    visible: shortcutsPage.activeProf !== null

                                    // App Title Row (clean, no duplicate primary button)
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Layout.leftMargin: 2
                                        spacing: 10

                                        Label {
                                            Layout.fillWidth: true
                                            text: shortcutsPage.activeProf ? shortcutsPage.activeProf.app : ""
                                            font.pixelSize: 18
                                            font.weight: Font.DemiBold
                                            elide: Text.ElideRight
                                        }

                                        Label {
                                            text: {
                                                var p = shortcutsPage.activeProf
                                                if (!p) return ""
                                                return p.shortcutCount === 1
                                                    ? qsTr("1 shortcut")
                                                    : qsTr("%1 shortcuts").arg(p.shortcutCount)
                                            }
                                            font.pixelSize: 12
                                            color: win.secondaryText
                                        }
                                    }

                                    // Skill Profile Card (subtle tonal elevation, tonal action instead of loud neon primary)
                                    InsetCard {
                                        Layout.fillWidth: true
                                        implicitHeight: appSkillRow.implicitHeight + 24

                                        RowLayout {
                                            id: appSkillRow
                                            anchors.fill: parent
                                            anchors.margins: 14
                                            spacing: 12

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 3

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
                                                    font.weight: Font.DemiBold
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
                                                        return qsTr("Attach a SKILL.md so SI Puck can run this app's CLI commands.")
                                                    }
                                                    font.pixelSize: 12
                                                    color: win.secondaryText
                                                    elide: Text.ElideRight
                                                }
                                            }

                                            ActionButton {
                                                visible: !!(shortcutsPage.activeProf && shortcutsPage.activeProf.skillAttached)
                                                text: qsTr("Inspect & Edit")
                                                tonal: true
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
                                                text: qsTr("Attach")
                                                tonal: true
                                                implicitHeight: 30
                                                onClicked: if (shortcutsPage.activeProf) backend.attachSkill(shortcutsPage.activeProf.skillPath, shortcutsPage.activeProf.app)
                                            }

                                            ActionButton {
                                                visible: !!(shortcutsPage.activeProf && !shortcutsPage.activeProf.skillFound && !shortcutsPage.activeProf.skillAttached)
                                                text: qsTr("Link File...")
                                                subtle: true
                                                implicitHeight: 30
                                                onClicked: skillDialog.open()
                                            }
                                        }
                                    }

                                    // Unified Inset-Grouped Shortcuts List (Hairline dividers, NOT box-per-row wireframe!)
                                    InsetCard {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        clip: true

                                        ListView {
                                            id: shortcutsList
                                            objectName: "shortcutsList"
                                            anchors.fill: parent
                                            clip: true
                                            model: shortcutsPage.activeProf ? shortcutsPage.activeProf.shortcuts : []
                                            delegate: Item {
                                                required property var modelData
                                                required property int index
                                                width: ListView.view.width
                                                height: scRow.implicitHeight + 24

                                                Rectangle {
                                                    visible: index > 0
                                                    anchors.top: parent.top
                                                    anchors.left: parent.left
                                                    anchors.right: parent.right
                                                    anchors.leftMargin: 16
                                                    anchors.rightMargin: 16
                                                    height: 1
                                                    color: win.hairlineColor
                                                }

                                                RowLayout {
                                                    id: scRow
                                                    anchors.fill: parent
                                                    anchors.leftMargin: 16
                                                    anchors.rightMargin: 12
                                                    anchors.topMargin: 12
                                                    anchors.bottomMargin: 12
                                                    spacing: 8

                                                    ColumnLayout {
                                                        Layout.fillWidth: true
                                                        spacing: 2

                                                        Label {
                                                            Layout.fillWidth: true
                                                            text: modelData.name
                                                            font.weight: Font.DemiBold
                                                            font.pixelSize: 14
                                                            elide: Text.ElideRight
                                                        }

                                                        Label {
                                                            Layout.fillWidth: true
                                                            text: modelData.shortCommand
                                                            font.pixelSize: 12
                                                            color: win.secondaryText
                                                            elide: Text.ElideRight
                                                        }
                                                    }

                                                    ActionButton {
                                                        text: qsTr("Run")
                                                        tonal: true
                                                        implicitHeight: 28
                                                        leftPadding: 12
                                                        rightPadding: 12
                                                        onClicked: backend.runAction("shortcut", modelData.name)
                                                    }

                                                    ActionButton {
                                                        text: qsTr("Edit")
                                                        subtle: true
                                                        implicitHeight: 28
                                                        leftPadding: 10
                                                        rightPadding: 10
                                                        onClicked: shortcutDialog.openForEdit(modelData)
                                                    }

                                                    ActionButton {
                                                        text: qsTr("Remove")
                                                        subtle: true
                                                        danger: true
                                                        implicitHeight: 28
                                                        leftPadding: 10
                                                        rightPadding: 10
                                                        onClicked: backend.removeShortcut(modelData.name)
                                                    }
                                                }
                                            }
                                        }

                                        ColumnLayout {
                                            anchors.centerIn: parent
                                            width: Math.min(parent.width - 48, 340)
                                            visible: shortcutsList.count === 0
                                            spacing: 8

                                            Label {
                                                Layout.fillWidth: true
                                                horizontalAlignment: Text.AlignHCenter
                                                text: qsTr("No pinned shortcuts yet")
                                                font.pixelSize: 15
                                                font.weight: Font.DemiBold
                                            }

                                            Label {
                                                Layout.fillWidth: true
                                                horizontalAlignment: Text.AlignHCenter
                                                wrapMode: Text.Wrap
                                                text: (shortcutsPage.activeProf && shortcutsPage.activeProf.skillAttached)
                                                    ? qsTr("SI Puck can already run all %1 skill commands by voice, or click Inspect & Edit to pin any command.").arg(shortcutsPage.activeProf.skillCommands)
                                                    : qsTr("Click New Shortcut to add a keyboard shortcut or command for this app.")
                                                font.pixelSize: 13
                                                color: win.secondaryText
                                            }
                                        }
                                    }
                                }

                                Label {
                                    anchors.centerIn: parent
                                    visible: shortcutsPage.activeProf === null
                                    text: qsTr("Press N to add a shortcut or K to attach a skill")
                                    color: win.secondaryText
                                }
                            }
                        }
                    }
                }
            }

            // =====================================================================
            // PAGE 2: CONNECTION & SETUP (macOS System Settings Inset Grouped Lists)
            // =====================================================================
            Flickable {
                contentWidth: width
                contentHeight: connContainer.implicitHeight + 56
                clip: true

                ColumnLayout {
                    id: connContainer
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.top: parent.top
                    anchors.topMargin: 28
                    width: Math.min(parent.width - 56, 720)
                    spacing: 16

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 3

                        Label {
                            text: qsTr("Connection")
                            font.pixelSize: 22
                            font.weight: Font.DemiBold
                        }
                        Label {
                            text: qsTr("Pairing credentials, LAN bridge service, and Puck OS settings for this computer.")
                            font.pixelSize: 13
                            color: win.secondaryText
                        }
                    }

                    // Section 1: This Computer & Pairing
                    Label {
                        Layout.topMargin: 4
                        Layout.leftMargin: 4
                        text: qsTr("PAIRING & IDENTITY")
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                        font.letterSpacing: 0.8
                        color: win.tertiaryText
                    }

                    InsetCard {
                        Layout.fillWidth: true
                        implicitHeight: pairGroup.implicitHeight

                        ColumnLayout {
                            id: pairGroup
                            anchors.fill: parent
                            spacing: 0

                            // Machine Name Row
                            RowLayout {
                                Layout.fillWidth: true
                                Layout.margins: 14
                                spacing: 12

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Label { Layout.fillWidth: true; text: qsTr("Machine Name"); font.pixelSize: 14; font.weight: Font.Medium }
                                    Label { Layout.fillWidth: true; text: backend.machineName; font.pixelSize: 12; color: win.secondaryText }
                                }
                                ActionButton {
                                    text: qsTr("Rename")
                                    onClicked: nameDialog.open()
                                }
                            }

                            Rectangle { Layout.fillWidth: true; Layout.leftMargin: 14; Layout.rightMargin: 14; height: 1; color: win.hairlineColor }

                            // Bridge URL Row
                            RowLayout {
                                Layout.fillWidth: true
                                Layout.margins: 14
                                spacing: 12

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Label { Layout.fillWidth: true; text: qsTr("Bridge URL"); font.pixelSize: 14; font.weight: Font.Medium }
                                    Label {
                                        objectName: "urlLabel"
                                        Layout.fillWidth: true
                                        text: backend.bridgeUrl
                                        font.pixelSize: 12
                                        color: win.secondaryText
                                        elide: Text.ElideMiddle
                                    }
                                }
                                ActionButton {
                                    text: qsTr("Copy URL")
                                    onClicked: backend.copyUrl()
                                }
                            }

                            Rectangle { Layout.fillWidth: true; Layout.leftMargin: 14; Layout.rightMargin: 14; height: 1; color: win.hairlineColor }

                            // Bridge Secret Row
                            RowLayout {
                                Layout.fillWidth: true
                                Layout.margins: 14
                                spacing: 10

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Label { Layout.fillWidth: true; text: qsTr("Bridge Secret"); font.pixelSize: 14; font.weight: Font.Medium }
                                    Label { Layout.fillWidth: true; text: backend.maskedSecret; font.pixelSize: 12; color: win.secondaryText }
                                }
                                ActionButton {
                                    text: qsTr("Copy Secret")
                                    tonal: true
                                    onClicked: backend.copySecret()
                                }
                                ActionButton {
                                    text: qsTr("Rotate")
                                    subtle: true
                                    onClicked: backend.rotateSecret()
                                }
                            }
                        }
                    }

                    // Section 2: Puck Device & Firewall
                    Label {
                        Layout.topMargin: 4
                        Layout.leftMargin: 4
                        text: qsTr("PUCK DEVICE & NETWORK")
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                        font.letterSpacing: 0.8
                        color: win.tertiaryText
                    }

                    InsetCard {
                        Layout.fillWidth: true
                        implicitHeight: netGroup.implicitHeight

                        ColumnLayout {
                            id: netGroup
                            anchors.fill: parent
                            spacing: 0

                            RowLayout {
                                Layout.fillWidth: true
                                Layout.margins: 14
                                spacing: 10

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Label { Layout.fillWidth: true; text: qsTr("Puck LAN IP"); font.pixelSize: 14; font.weight: Font.Medium }
                                    Label {
                                        Layout.fillWidth: true
                                        text: backend.puckIp !== "" ? backend.puckIp : qsTr("Not set")
                                        font.pixelSize: 12
                                        color: win.secondaryText
                                    }
                                }
                                ActionButton {
                                    visible: backend.puckIp !== ""
                                    text: qsTr("Puck Console")
                                    onClicked: backend.openPuckConsole()
                                }
                                ActionButton {
                                    text: qsTr("Set IP")
                                    onClicked: puckIpDialog.open()
                                }
                            }

                            Rectangle { Layout.fillWidth: true; Layout.leftMargin: 14; Layout.rightMargin: 14; height: 1; color: win.hairlineColor }

                            RowLayout {
                                Layout.fillWidth: true
                                Layout.margins: 14
                                spacing: 10

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Label { Layout.fillWidth: true; text: qsTr("Desktop Context"); font.pixelSize: 14; font.weight: Font.Medium }
                                    Label {
                                        Layout.fillWidth: true
                                        text: backend.activeWindowClass !== ""
                                            ? qsTr("Workspace %1 · %2").arg(backend.activeWorkspace).arg(backend.activeWindowClass)
                                            : qsTr("Workspace %1").arg(backend.activeWorkspace)
                                        font.pixelSize: 12
                                        color: win.secondaryText
                                    }
                                }
                                ActionButton {
                                    text: qsTr("Test Toast")
                                    subtle: true
                                    onClicked: backend.runAction("notify", "Puck bridge is ready")
                                }
                                ActionButton {
                                    text: qsTr("Copy UFW")
                                    subtle: true
                                    onClicked: backend.copyFirewallRule()
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // Subtle Material 3 Floating Snackbar Toast
    Rectangle {
        visible: backend.banner !== ""
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 20
        implicitWidth: toastLbl.implicitWidth + 28
        implicitHeight: 38
        radius: 19
        color: win.surfaceRaised
        border.width: 1
        border.color: theme.accent
        z: 50

        Label {
            id: toastLbl
            anchors.centerIn: parent
            text: win.bannerText(backend.banner)
            font.pixelSize: 13
            font.weight: Font.Medium
            color: theme.foreground
        }
    }

    // =========================================================================
    // DIALOG: NEW / EDIT SHORTCUT
    // =========================================================================
    Dialog {
        id: shortcutDialog
        objectName: "shortcutDialog"
        anchors.centerIn: Overlay.overlay
        width: Math.min(540, win.width - 48)
        modal: true
        focus: true
        padding: 20
        title: editingName !== "" ? qsTr("Edit Shortcut") : qsTr("New Shortcut")
        Material.roundedScale: win.cardRadius
        background: Rectangle {
            color: theme.background
            border.width: 1
            border.color: win.hairlineColor
            radius: win.cardRadius
        }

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
        property string preselectAppName: ""
        property string prefillName: ""
        property string prefillCmd: ""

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
            errorText = ""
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
            if (event.key >= Qt.Key_F1 && event.key <= Qt.Key_F12) return "F" + (event.key - Qt.Key_F1 + 1)
            if (event.key >= Qt.Key_A && event.key <= Qt.Key_Z) return String.fromCharCode(event.key)
            if (event.key >= Qt.Key_0 && event.key <= Qt.Key_9) return String.fromCharCode(event.key)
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
            var prefix = (selectedAppId !== "" && selectedAppId !== "system")
                ? (selectedAppName.replace(" (Skill)", "") + " · ")
                : ""
            return prefix + parts.join(" + ")
        }

        function openForCurrent() {
            var cur = win.currentProfile()
            openForApp(cur ? cur.app : "")
        }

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
                if (needle === "omarchy") needle = "system"
                for (var i = 0; i < apps.length; ++i) {
                    var nm = (apps[i].name || "").toLowerCase()
                    var idLow = (apps[i].id || "").toLowerCase()
                    if (nm === needle || nm === needle + " (skill)" || idLow === needle) {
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
                if (prefillCmd !== "") scType = 1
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

            Label { text: qsTr("App"); font.pixelSize: 12; color: win.secondaryText }

            ComboBox {
                id: scAppCombo
                objectName: "scAppCombo"
                Layout.fillWidth: true
                implicitHeight: 40
                model: backend.installedApps
                textRole: "name"
                onActivated: function(index) { shortcutDialog.selectAppIndex(index) }
            }

            // Auto-detected SKILL.md banner
            InsetCard {
                Layout.fillWidth: true
                visible: !!(shortcutDialog.matchedSkill && shortcutDialog.matchedSkill.found)
                implicitHeight: detectedRow.implicitHeight + 16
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
                            font.weight: Font.DemiBold
                            color: theme.accent
                            elide: Text.ElideRight
                        }
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("%1 commands ready for Voice AI").arg(shortcutDialog.matchedSkill.commandCount || 0)
                            font.pixelSize: 11
                            color: win.secondaryText
                            elide: Text.ElideRight
                        }
                    }

                    ActionButton {
                        text: shortcutDialog.matchedSkill.attached ? qsTr("Attached") : qsTr("Attach Skill")
                        tonal: !shortcutDialog.matchedSkill.attached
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
                    color: win.secondaryText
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

            Label { text: qsTr("Suggested shortcuts"); font.pixelSize: 12; color: win.secondaryText }

            Flow {
                Layout.fillWidth: true
                spacing: 6

                Repeater {
                    model: shortcutDialog.appPresets
                    delegate: AbstractButton {
                        id: presetBtn
                        required property var modelData
                        implicitHeight: 30
                        topInset: 0
                        bottomInset: 0
                        leftInset: 0
                        rightInset: 0
                        topPadding: 0
                        bottomPadding: 0
                        leftPadding: 10
                        rightPadding: 10
                        hoverEnabled: true
                        focusPolicy: Qt.NoFocus
                        onClicked: shortcutDialog.applyPreset(modelData)
                        background: Rectangle {
                            radius: win.ctrlRadius
                            color: presetBtn.hovered ? win.surfaceRaised : win.surfaceColor
                            border.width: 1
                            border.color: scNameField.text === modelData.slug ? theme.accent : win.hairlineColor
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
                    onTextChanged: shortcutDialog.errorText = ""
                    onAccepted: {
                        if (shortcutDialog.scType === 0) scKeyField.forceActiveFocus()
                        else scCmdField.forceActiveFocus()
                    }
                }

                ActionButton {
                    objectName: "scTypeKeyBtn"
                    implicitHeight: 40
                    text: qsTr("Keys")
                    tonal: shortcutDialog.scType === 0
                    subtle: shortcutDialog.scType !== 0
                    onClicked: { shortcutDialog.scType = 0; shortcutDialog.recording = false }
                }

                ActionButton {
                    objectName: "scTypeCmdBtn"
                    implicitHeight: 40
                    text: qsTr("Command")
                    tonal: shortcutDialog.scType === 1
                    subtle: shortcutDialog.scType !== 1
                    onClicked: { shortcutDialog.scType = 1; shortcutDialog.recording = false; scCmdField.forceActiveFocus() }
                }
            }

            // Keyboard Shortcut Builder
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
                        tonal: shortcutDialog.modCtrl
                        onClicked: shortcutDialog.modCtrl = !shortcutDialog.modCtrl
                    }
                    ActionButton {
                        objectName: "modSuperBtn"
                        Layout.fillWidth: true
                        implicitHeight: 32
                        text: "Super"
                        tonal: shortcutDialog.modSuper
                        onClicked: shortcutDialog.modSuper = !shortcutDialog.modSuper
                    }
                    ActionButton {
                        objectName: "modAltBtn"
                        Layout.fillWidth: true
                        implicitHeight: 32
                        text: "Alt"
                        tonal: shortcutDialog.modAlt
                        onClicked: shortcutDialog.modAlt = !shortcutDialog.modAlt
                    }
                    ActionButton {
                        objectName: "modShiftBtn"
                        Layout.fillWidth: true
                        implicitHeight: 32
                        text: "Shift"
                        tonal: shortcutDialog.modShift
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
                        tonal: shortcutDialog.recording
                        onClicked: {
                            shortcutDialog.recording = !shortcutDialog.recording
                            if (shortcutDialog.recording) keyCaptureItem.forceActiveFocus()
                        }
                    }
                }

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

                InsetCard {
                    Layout.fillWidth: true
                    implicitHeight: 36

                    Label {
                        objectName: "scPreviewLabel"
                        anchors.centerIn: parent
                        text: shortcutDialog.keyToken !== ""
                            ? shortcutDialog.comboPreview()
                            : qsTr("Click a suggested shortcut above, or pick modifiers + key")
                        font.pixelSize: 13
                        font.weight: shortcutDialog.keyToken !== "" ? Font.DemiBold : Font.Normal
                        color: shortcutDialog.keyToken !== "" ? theme.accent : win.secondaryText
                    }
                }
            }

            // CLI Command Builder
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
                color: win.dangerColor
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

    // =========================================================================
    // DIALOG: EDIT & INSPECT SKILL
    // =========================================================================
    Dialog {
        id: skillEditDialog
        objectName: "skillEditDialog"
        anchors.centerIn: Overlay.overlay
        width: Math.min(580, win.width - 48)
        modal: true
        focus: true
        padding: 20
        title: qsTr("Edit Skill")
        Material.roundedScale: win.cardRadius
        background: Rectangle {
            color: theme.background
            border.width: 1
            border.color: win.hairlineColor
            radius: win.cardRadius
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
                    Label { text: qsTr("App name"); font.pixelSize: 12; color: win.secondaryText }
                    TextField { id: skillAppField; objectName: "skillAppField"; Layout.fillWidth: true; implicitHeight: 38 }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    Label { text: qsTr("Allowed CLI prefixes"); font.pixelSize: 12; color: win.secondaryText }
                    TextField {
                        id: skillPrefixesField
                        objectName: "skillPrefixesField"
                        Layout.fillWidth: true
                        implicitHeight: 38
                        placeholderText: qsTr("e.g. omarchy-shell uber-notebook")
                    }
                }
            }

            Label { text: qsTr("SKILL.md file path"); font.pixelSize: 12; color: win.secondaryText }
            TextField { id: skillPathField; objectName: "skillPathField"; Layout.fillWidth: true; implicitHeight: 38 }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Parsed commands (%1)").arg(skillEditDialog.allCommands.length)
                    font.pixelSize: 12
                    color: win.secondaryText
                }
                TextField {
                    id: skillCmdFilter
                    Layout.preferredWidth: 210
                    implicitHeight: 32
                    placeholderText: qsTr("Filter commands...")
                    onTextChanged: skillEditDialog.cmdSearch = text
                }
            }

            InsetCard {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(210, Math.max(80, skillCmdsList.contentHeight))
                clip: true

                ListView {
                    id: skillCmdsList
                    anchors.fill: parent
                    clip: true
                    model: {
                        var _q = skillEditDialog.cmdSearch
                        var _a = skillEditDialog.allCommands
                        return skillEditDialog.filteredCommands()
                    }
                    delegate: Item {
                        required property var modelData
                        required property int index
                        readonly property bool hasArgs: (modelData.cmd || "").indexOf("<") >= 0 || (modelData.cmd || "").indexOf("[") >= 0
                        width: ListView.view.width
                        height: cmdRow.implicitHeight + 14

                        Rectangle {
                            visible: index > 0
                            anchors.top: parent.top
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            height: 1
                            color: win.hairlineColor
                        }

                        RowLayout {
                            id: cmdRow
                            anchors.fill: parent
                            anchors.margins: 8
                            anchors.leftMargin: 12
                            anchors.rightMargin: 10
                            spacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 1
                                Label { Layout.fillWidth: true; text: modelData.cmd; font.pixelSize: 12; font.weight: Font.Medium; elide: Text.ElideRight }
                                Label { Layout.fillWidth: true; visible: (modelData.desc || "") !== ""; text: modelData.desc; font.pixelSize: 11; color: win.secondaryText; elide: Text.ElideRight }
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
                                tonal: true
                                implicitHeight: 26
                                leftPadding: 8
                                rightPadding: 8
                                onClicked: backend.runAction("skill", "run " + skillEditDialog.skillOrigName + " " + modelData.cmd)
                            }
                        }
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                visible: skillEditDialog.skillErrText !== ""
                text: skillEditDialog.skillErrText
                font.pixelSize: 12
                color: win.dangerColor
                wrapMode: Text.Wrap
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 4
                spacing: 8

                ActionButton {
                    text: qsTr("Detach")
                    subtle: true
                    danger: true
                    implicitHeight: 36
                    onClicked: { backend.detachSkill(skillEditDialog.skillOrigName); skillEditDialog.close() }
                }
                Item { Layout.fillWidth: true }
                ActionButton { text: qsTr("Cancel"); subtle: true; implicitHeight: 36; onClicked: skillEditDialog.close() }
                ActionButton { text: qsTr("Save Skill"); primary: true; implicitHeight: 36; onClicked: skillEditDialog.saveSkill() }
            }
        }
    }

    // =========================================================================
    // DIALOG: ATTACH APP SKILL
    // =========================================================================
    Dialog {
        id: skillDialog
        objectName: "skillDialog"
        anchors.centerIn: Overlay.overlay
        width: Math.min(540, win.width - 48)
        modal: true
        focus: true
        padding: 20
        title: qsTr("Attach App Skill")
        Material.roundedScale: win.cardRadius
        background: Rectangle {
            color: theme.background
            border.width: 1
            border.color: win.hairlineColor
            radius: win.cardRadius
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
                color: win.secondaryText
                wrapMode: Text.Wrap
            }

            InsetCard {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(250, Math.max(88, availSkillsList.contentHeight))
                clip: true

                ListView {
                    id: availSkillsList
                    objectName: "availSkillsList"
                    anchors.fill: parent
                    clip: true
                    model: backend.availableSkills
                    delegate: Item {
                        required property var modelData
                        required property int index
                        width: ListView.view.width
                        height: skRow.implicitHeight + 18

                        Rectangle {
                            visible: index > 0
                            anchors.top: parent.top
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            height: 1
                            color: win.hairlineColor
                        }

                        RowLayout {
                            id: skRow
                            anchors.fill: parent
                            anchors.margins: 10
                            anchors.leftMargin: 12
                            spacing: 10

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label { Layout.fillWidth: true; text: modelData.app + " (" + modelData.name + ")"; font.pixelSize: 13; font.weight: Font.DemiBold; elide: Text.ElideRight }
                                Label {
                                    Layout.fillWidth: true
                                    text: (modelData.prefixes !== "" ? modelData.prefixes + " · " : "") + qsTr("%1 commands").arg(modelData.commandCount)
                                    font.pixelSize: 11
                                    color: win.secondaryText
                                    elide: Text.ElideRight
                                }
                            }

                            ActionButton {
                                text: modelData.attached ? qsTr("Detach") : qsTr("Attach")
                                tonal: !modelData.attached
                                subtle: modelData.attached
                                implicitHeight: 28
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
            }

            Label { text: qsTr("Or attach a custom SKILL.md path"); font.pixelSize: 12; color: win.secondaryText }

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
                        if (backend.attachSkill(text)) text = ""
                    }
                }
                ActionButton {
                    text: qsTr("Attach")
                    primary: true
                    implicitHeight: 40
                    onClicked: {
                        if (backend.attachSkill(customSkillPathField.text)) customSkillPathField.text = ""
                    }
                }
            }
        }
    }

    // =========================================================================
    // DIALOGS: MACHINE NAME, PUCK IP, KEYBOARD HELP
    // =========================================================================
    Dialog {
        id: nameDialog
        objectName: "nameDialog"
        anchors.centerIn: Overlay.overlay
        width: Math.min(400, win.width - 48)
        modal: true
        focus: true
        padding: 20
        title: qsTr("Machine Name")
        Material.roundedScale: win.cardRadius
        background: Rectangle { color: theme.background; border.width: 1; border.color: win.hairlineColor; radius: win.cardRadius }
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
        Material.roundedScale: win.cardRadius
        background: Rectangle { color: theme.background; border.width: 1; border.color: win.hairlineColor; radius: win.cardRadius }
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
        background: Rectangle { color: theme.background; border.width: 1; border.color: win.hairlineColor; radius: win.cardRadius }

        ColumnLayout {
            spacing: 8
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: [
                    { keys: "1 / 2 / 3", action: qsTr("Switch Activity, Apps & Skills, Connection") },
                    { keys: "N", action: qsTr("Add a shortcut") },
                    { keys: "K", action: qsTr("Attach a skill file") },
                    { keys: "Ctrl+Shift+S", action: qsTr("Start or stop the bridge") },
                    { keys: "Ctrl+R", action: qsTr("Restart the bridge service") },
                    { keys: "E", action: qsTr("Rename this machine") },
                    { keys: "U", action: qsTr("Copy bridge URL") },
                    { keys: "C", action: qsTr("Copy bridge secret") },
                    { keys: "R", action: qsTr("Rotate bridge secret") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24
                    Label { Layout.preferredWidth: 88; text: modelData.keys; color: theme.accent; font.weight: Font.DemiBold }
                    Label { text: modelData.action }
                }
            }
        }
    }
}
