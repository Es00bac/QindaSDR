// SPDX-License-Identifier: LGPL-3.0-or-later
import QtQuick
import QindaTK as Tk
Tk.Flex {
    id: root
    objectName: "packetCaptureView"
    property string selectedJson: "Select a decoded message to inspect its fields."
    direction: Tk.Flex.Column
    gap: Tk.Theme.space.md
    Tk.Flex {
        gap: Tk.Theme.space.md
        Metric { label: "CAPTURE CENTER"; value: packetCapture.frequency.toFixed(3); note: "MHz · slice " + (packetCapture.frequency - 1.024).toFixed(3) + "–" + (packetCapture.frequency + 1.024).toFixed(3) }
        Metric { label: "SAVED RAW BURSTS"; value: String(packetCapture.captureCount); note: "Latest 200 files shown · unknown protocols retained" }
        Metric { label: "DECODED THIS RUN"; value: String(packetCapture.decodedCount); note: "Recognized messages also saved as JSON lines" }
        Metric { label: "CAPTURE STORAGE"; value: (packetCapture.usedBytes / 1048576).toFixed(1); note: "MiB · stops near 512 MiB; files are kept" }
    }
    Tk.Flex {
        gap: Tk.Theme.space.sm
        align: Tk.Flex.Center
        Repeater {
            model: [{mhz: 315, hint: "Car remotes and tyre pressure sensors"}, {mhz: 345, hint: "Wireless security sensors"}, {mhz: 433.92, hint: "Weather stations, remotes and many small devices"}, {mhz: 915, hint: "Sensors, meters and other digital bursts"}]
            Tk.Button { required property var modelData; text: modelData.mhz + " MHz"; checked: packetCapture.frequency === modelData.mhz; onClicked: packetCapture.frequency = modelData.mhz; tooltip: modelData.hint }
        }
        Tk.TextField {
            id: customCentre
            objectName: "captureCentre"
            implicitWidth: 110
            placeholderText: "Other MHz"
            validator: DoubleValidator { bottom: 1.6; top: 1764.9; decimals: 4; locale: "C"; notation: DoubleValidator.StandardNotation }
            tooltip: "Capture around any other centre frequency"
            Accessible.name: "Custom capture centre in megahertz"
            onAccepted: { packetCapture.frequency = Number(text); text = "" }
        }
        Tk.Button { objectName: "captureButton"; text: packetCapture.active ? "Stop capture" : "Start capture"; variant: packetCapture.active ? "outline" : "accent"; tooltip: "Tune to the selected band and save candidate bursts automatically"; onClicked: packetCapture.active ? packetCapture.stop() : packetCapture.start() }
        Tk.Button { text: "Record 2 seconds"; available: packetCapture.active; tooltip: "Save raw I/Q even if automatic detectors do not trigger"; onClicked: packetCapture.captureNow() }
        Tk.Button { text: "Open capture folder"; onClicked: packetCapture.openDirectory() }
    }
    Tk.Label { text: packetCapture.status; wrapMode: Text.WordWrap; muted: true }
    Tk.Label { text: "Auto capture: OOK/FSK pulse detection plus 6 dB wideband energy rises. Bursts are candidates, not verified digital packets. Some modulations may not trigger or decode."; wrapMode: Text.WordWrap; muted: true; font.pixelSize: Tk.Theme.font.small; Tk.Flex.shrink: 0 }
    Tk.Flex {
        Tk.Flex.flex: 1
        gap: Tk.Theme.space.md
        Rectangle {
            color: Tk.Theme.color.panel
            radius: Tk.Theme.radius.md
            Tk.Flex.flex: 1
            Tk.Flex {
                anchors.fill: parent; padding: Tk.Theme.space.md
                direction: Tk.Flex.Column; gap: Tk.Theme.space.sm
                Tk.Label { text: "RAW I/Q CAPTURES  ·  SAVED UTC"; muted: true; font.pixelSize: Tk.Theme.font.caption }
                ListView {
                    id: bursts
                    Tk.Flex.flex: 1; clip: true
                    spacing: Tk.Theme.space.md
                    model: packetCapture.captures
                    delegate: Tk.Flex {
                        required property var modelData
                        width: ListView.view.width
                        direction: Tk.Flex.Column; gap: Tk.Theme.space.xs
                        Tk.Label { text: modelData.file; color: Tk.Theme.color.accent; font.family: Tk.Theme.font.monoFamily }
                        Tk.Label { text: modelData.time; muted: true; font.pixelSize: Tk.Theme.font.caption }
                        Tk.Label { text: modelData.detector + " · " + (modelData.duration * 1000).toFixed(0) + " ms · " + (modelData.bytes / 1024).toFixed(0) + " KiB"; muted: true; font.pixelSize: Tk.Theme.font.small }
                    }
                    Tk.Label { anchors.fill: parent; visible: bursts.count === 0; text: "No burst files yet.\n\nChoose a band and start capture. Received burst candidates are saved as unsigned 8-bit I/Q with tuning metadata. Continuous or unfamiliar signals can be recorded with the 2-second button."; wrapMode: Text.WordWrap; verticalAlignment: Text.AlignTop; muted: true }
                }
            }
        }
        Rectangle {
            color: Tk.Theme.color.panel
            radius: Tk.Theme.radius.md
            Tk.Flex.flex: 1
            Tk.Flex {
                anchors.fill: parent; padding: Tk.Theme.space.md
                direction: Tk.Flex.Column; gap: Tk.Theme.space.sm
                Tk.Label { text: "RECOGNIZED MESSAGES  ·  RTL_433"; muted: true; font.pixelSize: Tk.Theme.font.caption }
                ListView {
                    id: packets
                    Tk.Flex.flex: 1; clip: true; spacing: Tk.Theme.space.sm
                    model: packetCapture.packets
                    delegate: Tk.Button {
                        required property var modelData
                        width: ListView.view.width
                        text: modelData.model + "  ·  " + modelData.frequency + " MHz  ·  " + modelData.time
                        tooltip: "Inspect decoded packet fields"
                        onClicked: root.selectedJson = modelData.json
                    }
                    Tk.Label { anchors.fill: parent; visible: packets.count === 0; text: "No recognized messages this run. Raw captures are still useful when the protocol is unknown.\n\nDecoded JSON is saved in each capture session’s decoded.jsonl file; radio fields remain the decoder’s report."; wrapMode: Text.WordWrap; verticalAlignment: Text.AlignTop; muted: true }
                }
                Flickable {
                    Tk.Flex.flex: 1; clip: true
                    contentWidth: width; contentHeight: json.implicitHeight
                    Text { id: json; width: parent.width; text: root.selectedJson; textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere; color: Tk.Theme.color.textMuted; font.family: Tk.Theme.font.monoFamily; font.pixelSize: Tk.Theme.font.small }
                }
            }
        }
    }
    Tk.Label { text: "Single receiver: one band at a time. Aircraft reception pauses during device capture, and retuning the radio's capture centre ends it. Bluetooth drone-ID logging continues independently."; wrapMode: Text.WordWrap; muted: true; font.pixelSize: Tk.Theme.font.small }
    Tk.Label { text: "Files: " + packetCapture.directory; selectable: true; muted: true; font.pixelSize: Tk.Theme.font.caption }
}
