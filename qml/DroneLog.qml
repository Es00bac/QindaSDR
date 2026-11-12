// SPDX-License-Identifier: LGPL-3.0-or-later
import QtQuick
import QindaTK as Tk
Tk.Flex {
    objectName: "droneLookup"
    direction: Tk.Flex.Column
    gap: Tk.Theme.space.md
    Tk.Flex {
        gap: Tk.Theme.space.md
        Metric { label: "IDENTIFIERS LOGGED"; value: String(droneLog.total); note: "Saved across application restarts" }
        Metric { label: "ID OBSERVATIONS"; value: String(droneLog.observations); note: "Received identifier reports, grouped by ID" }
        Metric { label: "REMOTE ID SCANNERS"; value: droneScanner.active || espReceiver.ready ? "LISTENING" : droneScanner.enabled || espReceiver.connected ? "WAITING" : "STOPPED"; note: "Bluetooth + optional ESP32 Wi-Fi/BLE receiver" }
    }
    Tk.Flex {
        gap: Tk.Theme.space.sm
        align: Tk.Flex.Center
        Tk.ComboBox { id: serialPorts; Tk.Flex.flex: 1; model: espReceiver.ports; textRole: "label"; valueRole: "path"; tooltip: "USB serial receiver port" }
        Tk.Button { text: "Refresh ports"; onClicked: espReceiver.refreshPorts() }
        Tk.Button { text: espReceiver.connected ? "Disconnect ESP32" : "Connect ESP32"; available: espReceiver.connected || espReceiver.ports.length > 0; tooltip: "Connect the receiver's 115200-baud JSON output"; onClicked: espReceiver.connected ? espReceiver.disconnectPort() : espReceiver.openPort(serialPorts.currentValue) }
    }
    Tk.Label { text: espReceiver.status; wrapMode: Text.WordWrap; muted: true; font.pixelSize: Tk.Theme.font.small }
    Rectangle {
        implicitHeight: Tk.Theme.size.control * 1.7
        color: droneLog.error.length ? Tk.Theme.color.dangerSubtle : Tk.Theme.color.panel
        radius: Tk.Theme.radius.sm
        Tk.Flex {
            anchors.fill: parent
            padding: Tk.Theme.space.sm
            gap: Tk.Theme.space.sm
            align: Tk.Flex.Center
            Tk.Label { text: droneTestFixture ? "TEST FIXTURE — NOT LIVE RECEPTION" : droneLog.error.length ? "Log error: " + droneLog.error : droneScanner.status; Tk.Flex.flex: 1; wrapMode: Text.WordWrap }
            Tk.Button { objectName: "droneScanToggle"; text: droneScanner.enabled ? "Stop ID scanning" : "Start ID scanning"; variant: droneScanner.enabled ? "outline" : "accent"; onClicked: droneScanner.setEnabled(!droneScanner.enabled); tooltip: "Control Bluetooth scanning independently of the RTL-SDR" }
        }
    }
    Tk.Flex {
        gap: Tk.Theme.space.sm
        Tk.TextField { objectName: "droneQuery"; Tk.Flex.flex: 1; placeholderText: "Look up a serial number, registration ID or session ID in your log…"; text: droneLog.query; clearable: true; onTextEdited: droneLog.query = text; onCleared: droneLog.query = ""; tooltip: "Search all saved identifiers; matches are case-insensitive" }
        Tk.Button { text: "Export log"; available: droneLog.total > 0; tooltip: "Export every saved identifier to a CSV in Documents"; onClicked: droneLog.exportCsv() }
    }
    Tk.Flex {
        Tk.Flex.flex: 1
        gap: Tk.Theme.space.md
        Rectangle {
            Tk.Flex.flex: 1
            color: Tk.Theme.color.panel
            radius: Tk.Theme.radius.md
            Tk.Flex {
                anchors.fill: parent
                padding: Tk.Theme.space.md
                direction: Tk.Flex.Column
                gap: Tk.Theme.space.sm
                Tk.Label { text: "SAVED IDENTIFIERS  ·  " + droneLog.rows.length + " shown (latest 500 matches)"; muted: true; font.pixelSize: Tk.Theme.font.caption }
                ListView {
                    id: ids
                    objectName: "droneIdList"
                    Tk.Flex.flex: 1
                    clip: true
                    spacing: Tk.Theme.space.sm
                    model: droneLog.rows
                    delegate: Tk.Button {
                        required property var modelData
                        width: ListView.view.width
                        height: Tk.Theme.size.control * 2.9
                        text: modelData.id
                        checked: droneLog.selected.id === modelData.id && droneLog.selected.type === modelData.type
                        tooltip: "Show encounter history for " + modelData.id
                        onClicked: droneLog.select(modelData.type, modelData.id)
                        contentItem: Tk.Flex {
                            direction: Tk.Flex.Column
                            gap: Tk.Theme.space.xs
                            Tk.Label { text: modelData.id; font.family: Tk.Theme.font.monoFamily; color: Tk.Theme.color.accent; font.bold: true }
                            Tk.Label { text: modelData.kind + "  ·  " + modelData.aircraftType; muted: true }
                            Tk.Label { text: "Last " + modelData.lastSeen + "  ·  " + modelData.messages + " observations"; muted: true; font.pixelSize: Tk.Theme.font.caption }
                        }
                    }
                    Tk.Label {
                        visible: ids.count === 0
                        anchors.fill: parent
                        wrapMode: Text.WordWrap
                        verticalAlignment: Text.AlignTop
                        muted: true
                        text: droneLog.query.length ? "No saved identifier matches this query.\n\nThis lookup searches your local encounters. It does not establish whether a drone is registered."
                            : "No drone IDs logged yet.\n\nReceived Remote ID identifiers will appear automatically and stay saved when you close the app.\n\nWi-Fi Remote ID requires a connected compatible ESP32 receiver. An empty log does not establish that no drones are nearby."
                    }
                }
            }
        }
        Tk.Flex {
            implicitWidth: 348
            Tk.Flex.shrink: 0
            direction: Tk.Flex.Column
            gap: Tk.Theme.space.sm
            Tk.Label { text: "IDENTIFIER LOOKUP"; muted: true; font.pixelSize: Tk.Theme.font.caption; font.letterSpacing: Tk.Theme.font.trackingWide }
            Tk.Label { text: droneLog.selected.id || "Select a logged identifier"; font.family: Tk.Theme.font.monoFamily; color: Tk.Theme.color.accent; wrapMode: Text.WrapAnywhere; selectable: true }
            Tk.Label { text: droneLog.selected.kind || "Serial / CAA registration / session ID"; muted: true }
            Tk.Label { text: droneLog.selected.aircraftType || "Aircraft type comes from the broadcast"; muted: true }
            Tk.Label { text: droneLog.selected.source || "Select an ID to see its receiver source"; muted: true; font.pixelSize: Tk.Theme.font.small }
            Tk.Label { text: "First seen: " + (droneLog.selected.firstSeen || "—"); font.pixelSize: Tk.Theme.font.small }
            Tk.Label { text: "Last seen:  " + (droneLog.selected.lastSeen || "—"); font.pixelSize: Tk.Theme.font.small }
            Tk.Label { text: "Last signal: " + (droneLog.selected.rssi === undefined || droneLog.selected.rssi === -127 ? "—" : droneLog.selected.rssi + " dBm"); font.pixelSize: Tk.Theme.font.small }
            Tk.Flex {
                gap: Tk.Theme.space.sm
                Tk.Button { text: "Copy ID"; available: !!droneLog.selected.id; onClicked: droneLog.copySelected(); tooltip: "Copy the selected broadcast identifier" }
                Tk.Button { text: "FAA compliance search ↗"; Tk.Flex.flex: 1; onClicked: droneLog.openComplianceSearch(); tooltip: "Open the FAA public Declaration of Compliance list in your browser" }
            }
            Tk.Label { text: "The FAA public list covers compliant makes/models. Matching a broadcast serial to its FAA registration is restricted to authorized agencies. A received ID is a broadcast claim, not verified registration."; wrapMode: Text.WordWrap; muted: true; font.pixelSize: Tk.Theme.font.small; Tk.Flex.shrink: 0 }
            Tk.Divider {}
            Tk.Label { text: "ENCOUNTER HISTORY  ·  UTC"; muted: true; font.pixelSize: Tk.Theme.font.caption }
            ListView {
                objectName: "droneEncounters"
                Tk.Flex.flex: 1
                clip: true
                spacing: Tk.Theme.space.sm
                model: droneLog.encounters
                delegate: Tk.Label {
                    required property var modelData
                    width: ListView.view.width
                    text: modelData.firstSeen + "\n→ " + modelData.lastSeen + "  ·  " + modelData.messages + " observations"
                    font.pixelSize: Tk.Theme.font.small
                    wrapMode: Text.WordWrap
                    muted: true
                }
            }
            Tk.Label { text: "New encounter after a 60-second reception gap.\nLatest 100 encounters shown for this ID."; muted: true; wrapMode: Text.WordWrap; font.pixelSize: Tk.Theme.font.caption }
        }
    }
    Tk.Label { text: droneLog.exportStatus || "Saved locally: " + droneLog.path; muted: true; font.pixelSize: Tk.Theme.font.caption; selectable: true }
}
