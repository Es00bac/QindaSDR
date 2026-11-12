// SPDX-License-Identifier: LGPL-3.0-or-later
import QtQuick
import QtQuick.Window
import QindaTK as Tk
Window {
    id: window
    objectName: "observatoryWindow"
    width: 1380; height: 860
    minimumWidth: 1000; minimumHeight: 680
    visible: true
    property bool showDrones: openDroneLog
    property bool showPackets: openPacketCapture
    property bool showEsp: openEspSpectrum
    title: "QindaSDR — Signal Observatory"
    color: Tk.Theme.color.bg
    Component.onCompleted: Tk.Theme.applyPreset("sloom-dark")
    Tk.Flex {
        anchors.fill: parent
        direction: Tk.Flex.Column
        padding: Tk.Theme.space.lg
        gap: Tk.Theme.space.md
        Tk.Flex {
            implicitHeight: Tk.Theme.size.control * 2.4
            align: Tk.Flex.Center
            gap: Tk.Theme.space.md
            Item {
                implicitWidth: Tk.Theme.size.icon * 2; implicitHeight: Tk.Theme.size.icon * 2
                Image { anchors.fill: parent; source: "qrc:/data/qindasdr.svg"; fillMode: Image.PreserveAspectFit }
            }
            Tk.Flex {
                direction: Tk.Flex.Column
                gap: Tk.Theme.space.xs
                Tk.Label { text: "QindaSDR"; font.pixelSize: Tk.Theme.font.display * 1.3; font.bold: true }
                Tk.Label { text: "S I G N A L   O B S E R V A T O R Y"; muted: true; font.pixelSize: Tk.Theme.font.caption }
            }
            Tk.Spacer {}
            Tk.Label { text: "RTL-SDR  /  LOCAL RECEPTION"; muted: true; font.family: Tk.Theme.font.monoFamily }
            Tk.Button {
                objectName: "startStopButton"
                text: radio.running ? "Stop RTL-SDR" : "Start RTL-SDR"
                iconName: radio.running ? "square" : "play"
                variant: radio.running ? "outline" : "accent"
                tooltip: "Release or reconnect the USB receiver"
                onClicked: radio.running ? radio.stop() : radio.start()
            }
        }
        Tk.Flex {
            gap: Tk.Theme.space.sm
            align: Tk.Flex.Center
            Tk.Button { objectName: "skyButton"; text: "01   Aircraft / 1090 MHz"; iconName: "plane"; checked: !window.showEsp && !window.showDrones && !window.showPackets && radio.mode === "sky"; tooltip: "Decode aircraft broadcasts from your antenna"; onClicked: { window.showEsp = false; window.showDrones = false; window.showPackets = false; radio.sky() } }
            Tk.Button { objectName: "spectrumButton"; text: "02   Spectrum / waterfall"; iconName: "activity"; checked: !window.showEsp && !window.showDrones && !window.showPackets && radio.mode === "spectrum"; tooltip: "Inspect live radio energy across a 2.048 MHz slice"; onClicked: { window.showEsp = false; window.showDrones = false; window.showPackets = false; if (!packetCapture.active) radio.tune(radio.frequency) } }
            Tk.Button { objectName: "droneButton"; text: "03   Drone IDs / lookup"; checked: window.showDrones; tooltip: "Browse and search the persistent Bluetooth Remote ID log"; onClicked: { window.showEsp = false; window.showDrones = true; window.showPackets = false } }
            Tk.Button { objectName: "packetButton"; text: "04   Device capture"; checked: window.showPackets; tooltip: "Capture 433.92 or 915 MHz bursts and decode recognized packets"; onClicked: { window.showEsp = false; window.showPackets = true; window.showDrones = false } }
            Tk.Button { objectName: "espSpectrumButton"; text: "05   ESP32 SDR"; checked: window.showEsp; tooltip: "View the raw 2.4 GHz spectrum from ESP-SDR firmware"; onClicked: { window.showEsp = true; window.showDrones = false; window.showPackets = false } }
            Tk.Spacer {}
            Tk.Label { text: window.showEsp ? "2.4 GHz" : window.showPackets ? "Burst recorder" : window.showDrones ? "Bluetooth Remote ID" : radio.mode === "sky" ? "Live aircraft" : "Radio spectrum"; muted: true; Tk.Flex.shrink: 1 }
        }
        Loader {
            objectName: "modeContent"
            Tk.Flex.flex: 1
            source: window.showEsp ? "EspSpectrum.qml" : window.showPackets ? "Packets.qml" : window.showDrones ? "DroneLog.qml" : radio.mode === "sky" ? "Sky.qml" : "Spectrum.qml"
        }
        Rectangle {
            color: Tk.Theme.color.surface
            radius: Tk.Theme.radius.sm
            implicitHeight: Tk.Theme.size.control * 1.5
            Tk.Flex {
                anchors.fill: parent
                paddingLeft: Tk.Theme.space.md; paddingRight: Tk.Theme.space.md
                align: Tk.Flex.Center; gap: Tk.Theme.space.sm
                Rectangle { implicitWidth: Tk.Theme.space.sm; implicitHeight: Tk.Theme.space.sm; radius: width / 2; color: radio.running ? Tk.Theme.color.success : Tk.Theme.color.textMuted }
                Tk.Label { objectName: "receiverStatus"; text: radio.status; Tk.Flex.flex: 1 }
                Tk.Button { text: details.visible ? "Hide receiver details" : "Receiver details"; small: true; variant: "ghost"; onClicked: details.visible = !details.visible }
                Tk.Label { text: "QindaTK  ·  Receive only"; muted: true; font.pixelSize: Tk.Theme.font.caption }
            }
        }
        Rectangle {
            id: details
            visible: false
            color: Tk.Theme.color.panel
            implicitHeight: Tk.Theme.size.control * 5
            clip: true
            Flickable {
                anchors.fill: parent; anchors.margins: Tk.Theme.space.sm
                contentHeight: logText.implicitHeight
                contentWidth: width
                clip: true
                Text { id: logText; width: parent.width; text: radio.diagnostic || "No receiver messages yet."; color: Tk.Theme.color.textMuted; font.family: Tk.Theme.font.monoFamily; font.pixelSize: Tk.Theme.font.small; wrapMode: Text.Wrap }
            }
        }
    }
    Shortcut { sequence: "Space"; onActivated: radio.running ? radio.stop() : radio.start() }
    Shortcut { sequence: "Ctrl+1"; onActivated: { window.showEsp = false; window.showDrones = false; window.showPackets = false; radio.sky() } }
    Shortcut { sequence: "Ctrl+2"; onActivated: { window.showEsp = false; window.showDrones = false; window.showPackets = false; if (!packetCapture.active) radio.tune(radio.frequency) } }
    Shortcut { sequence: "Ctrl+3"; onActivated: { window.showEsp = false; window.showDrones = true; window.showPackets = false } }
    Shortcut { sequence: "Ctrl+5"; onActivated: { window.showEsp = true; window.showDrones = false; window.showPackets = false } }
    Shortcut { sequence: "Ctrl+4"; onActivated: { window.showEsp = false; window.showPackets = true; window.showDrones = false } }
}
