// SPDX-License-Identifier: LGPL-3.0-or-later
import QtQuick
import QindaTK as Tk
import QindaSDR 1.0
Tk.Flex {
    direction: Tk.Flex.Column
    gap: Tk.Theme.space.md
    Tk.Flex {
        gap: Tk.Theme.space.md
        Metric { label: "ESP32 CENTER"; value: espSdr.frequency.toFixed(0); note: "MHz · independent of the RTL-SDR" }
        Metric { label: "CAPTURE SAMPLE RATE"; value: (espSdr.sampleRate / 1000000).toFixed(0); note: "MS/s · 1,024-bin on-chip FFT" }
        Metric { label: "FFT COVERAGE"; value: espSdr.coverage < 0 ? "—" : espSdr.coverage.toFixed(1) + "%"; note: "Fraction of received samples actually analyzed" }
    }
    Tk.Flex {
        gap: Tk.Theme.space.sm
        Tk.ComboBox { id: ports; model: espReceiver.ports; textRole: "label"; valueRole: "path"; Tk.Flex.flex: 1; tooltip: "Use the ESP32-S3 native USB port" }
        Tk.Button { text: "Refresh"; onClicked: espReceiver.refreshPorts() }
        Tk.Button { text: espReceiver.connected ? "Disconnect ESP32" : "Connect ESP32"; available: espReceiver.connected || espReceiver.ports.length > 0; onClicked: espReceiver.connected ? espReceiver.disconnectPort() : espReceiver.openPort(ports.currentValue) }
        Tk.Button { text: espSdr.running ? "Stop spectrum" : "Start spectrum"; available: espSdr.available; variant: "accent"; onClicked: espSdr.running ? espSdr.stop() : espSdr.start() }
    }
    Tk.Label { text: espSdr.status; muted: true; wrapMode: Text.WordWrap; font.pixelSize: Tk.Theme.font.small }
    Tk.Flex {
        Tk.Flex.flex: 1
        gap: Tk.Theme.space.md
        Rectangle {
            Tk.Flex.flex: 1; color: Tk.Theme.color.canvas; radius: Tk.Theme.radius.md; clip: true
            EspPlot { anchors.fill: parent; receiver: espSdr; accent: Tk.Theme.color.accent; foreground: Tk.Theme.color.textMuted; background: Tk.Theme.color.canvas; gridColor: Tk.Theme.color.border; Accessible.role: Accessible.Graphic; Accessible.name: "ESP32 raw radio spectrum and waterfall" }
        }
        Tk.Flex {
            direction: Tk.Flex.Column; implicitWidth: 276; Tk.Flex.shrink: 0; gap: Tk.Theme.space.sm
            Tk.Label { text: "EXPLORE 2.4 GHz"; muted: true; font.letterSpacing: Tk.Theme.font.trackingWide }
            Tk.Flex {
                gap: Tk.Theme.space.sm
                Tk.TextField { id: frequency; text: String(espSdr.frequency); Tk.Flex.flex: 1; validator: IntValidator { bottom: 1850; top: 2700 } placeholderText: "MHz"; onAccepted: espSdr.tune(Number(text)); Accessible.name: "ESP32 center frequency in megahertz" }
                Tk.Button { text: "Tune"; available: espSdr.available; onClicked: espSdr.tune(Number(frequency.text)) }
            }
            Repeater {
                model: [{name:"Wi-Fi channel 1", mhz:2412},{name:"Wi-Fi channel 6", mhz:2437},{name:"Wi-Fi channel 11", mhz:2462},{name:"BLE advertising region", mhz:2480}]
                Tk.Button { required property var modelData; text: modelData.name + " · " + modelData.mhz; checked: espSdr.frequency === modelData.mhz; available: espSdr.available; onClicked: { frequency.text = String(modelData.mhz); espSdr.tune(modelData.mhz) } }
            }
            Tk.Label { text: "Wide blocks and hopping bursts show activity, not device identity."; muted: true; wrapMode: Text.WordWrap; font.pixelSize: Tk.Theme.font.small }
            Tk.Divider {}
            Tk.Button { text: "Save raw I/Q snapshot"; available: espSdr.available; onClicked: espSdr.captureSnapshot(); tooltip: "Capture 16,380 raw complex samples with a verified checksum and metadata" }
            Tk.Button { text: "Open ESP32 captures"; onClicked: espSdr.openCaptures() }
            Tk.Label { text: "16,380 samples · 0.41 ms. Viewing resumes after saving."; muted: true; wrapMode: Text.WordWrap; font.pixelSize: Tk.Theme.font.small }
            Tk.Label { visible: espSdr.savedCapture.length > 0; text: "Saved: " + espSdr.savedCapture.split('/').pop(); muted: true; wrapMode: Text.WrapAnywhere; font.pixelSize: Tk.Theme.font.caption }
            Tk.Spacer {}
            Tk.Label { text: "Frames " + espSdr.frames + " · CRC errors " + espSdr.crcErrors + " · missing frames " + espSdr.lostFrames; muted: true; wrapMode: Text.WordWrap; font.pixelSize: Tk.Theme.font.small }
            Tk.Label { text: "Relative power; tuning outside 2.4 GHz is experimental. Laptop Bluetooth still logs IDs; the ESP32 uses SDR mode."; muted: true; wrapMode: Text.WordWrap; font.pixelSize: Tk.Theme.font.small }
        }
    }
}
