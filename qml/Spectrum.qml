// SPDX-License-Identifier: LGPL-3.0-or-later
import QtQuick
import QindaTK as Tk
import QindaSDR 1.0
Tk.Flex {
    direction: Tk.Flex.Column
    gap: Tk.Theme.space.md
    Tk.Flex {
        gap: Tk.Theme.space.md
        Metric { label: "CENTER FREQUENCY"; value: radio.frequency.toFixed(3); note: "MHz · click the plot to retune" }
        Metric { label: "VISIBLE BANDWIDTH"; value: "2.048"; note: "MHz · 2,048-point Hann-window FFT" }
        Metric { label: "STRONGEST BIN"; value: radio.peakFrequency > 0 ? radio.peakFrequency.toFixed(3) : "—"; note: radio.peakPower > -120 ? radio.peakPower.toFixed(1) + " dBFS · relative digital power" : "Waiting for radio samples" }
    }
    Tk.Flex {
        Tk.Flex.flex: 1
        gap: Tk.Theme.space.md
        Rectangle {
            Tk.Flex.flex: 1
            color: Tk.Theme.color.canvas
            radius: Tk.Theme.radius.md
            clip: true
            RadioPlot {
                objectName: "spectrumPlot"
                anchors.fill: parent
                receiver: radio
                accent: Tk.Theme.color.accent
                background: Tk.Theme.color.canvas
                foreground: Tk.Theme.color.textMuted
                gridColor: Tk.Theme.color.border
                Accessible.role: Accessible.Graphic
                Accessible.name: "Live radio spectrum and waterfall centered at " + radio.frequency + " megahertz"
            }
        }
        Tk.Flex {
            implicitWidth: 306
            Tk.Flex.shrink: 0
            direction: Tk.Flex.Column
            gap: Tk.Theme.space.md
            Tk.Label { text: "EXPLORE THE SPECTRUM"; font.pixelSize: Tk.Theme.font.caption; font.letterSpacing: Tk.Theme.font.trackingWide; muted: true }
            Tk.Flex {
                gap: Tk.Theme.space.sm
                Tk.TextField {
                    id: frequency
                    objectName: "frequencyField"
                    Tk.Flex.flex: 1
                    text: radio.frequency.toFixed(3)
                    placeholderText: "Frequency in MHz"
                    validator: DoubleValidator { bottom: 24; top: 1766; decimals: 6; locale: "C"; notation: DoubleValidator.StandardNotation }
                    onAccepted: radio.tune(Number(text))
                    Accessible.name: "Center frequency in megahertz"
                }
                Tk.Button { text: "Tune"; variant: "accent"; onClicked: radio.tune(Number(frequency.text)); tooltip: "Tune to the entered frequency in MHz" }
            }
            Tk.Label { text: "Receiver gain  ·  " + radio.gain.toFixed(1) + " dB"; muted: true }
            Tk.Flex {
                gap: Tk.Theme.space.sm
                Repeater {
                    model: [28.0, 40.2, 49.6]
                    Tk.Button { required property real modelData; text: modelData.toFixed(1); checked: radio.gain === modelData; Tk.Flex.flex: 1; tooltip: "Set tuner gain to " + modelData + " dB"; onClicked: radio.setGain(modelData) }
                }
            }
            Tk.Divider {}
            Repeater {
                model: [
                    {name: "FM broadcast", frequency: 101.1, hint: "Wide, bright station signals"},
                    {name: "Weather radio", frequency: 162.45, hint: "Narrow continuous carriers"},
                    {name: "2-meter amateur", frequency: 145.0, hint: "Intermittent local activity"},
                    {name: "433 MHz devices", frequency: 433.92, hint: "Short bursts from nearby devices"},
                    {name: "915 MHz devices", frequency: 915.0, hint: "Sensors and digital bursts"},
                    {name: "Aircraft pulses", frequency: 1090.0, hint: "Brief transponder transmissions"}
                ]
                Tk.Button {
                    required property var modelData
                    text: modelData.name + "  ·  " + modelData.frequency
                    tooltip: modelData.hint
                    onClicked: radio.tune(modelData.frequency)
                    checked: Math.abs(radio.frequency - modelData.frequency) < 0.001
                }
            }
            Tk.Spacer {}
            Tk.Label { text: "READING THE WATERFALL"; muted: true; font.pixelSize: Tk.Theme.font.caption; font.letterSpacing: Tk.Theme.font.trackingWide }
            Tk.Label { text: "Left to right is frequency. New samples arrive at the top. Bright vertical stripes are sustained signals; brief flashes are bursts.\n\nPower is relative to the receiver’s digital scale. Gain and antenna placement change what you see."; muted: true; wrapMode: Text.WordWrap; font.pixelSize: Tk.Theme.font.small }
        }
    }
}
