// SPDX-License-Identifier: LGPL-3.0-or-later
import QtQuick
import QindaTK as Tk
import QindaSDR 1.0
Tk.Flex {
    direction: Tk.Flex.Column
    gap: Tk.Theme.space.md
    Tk.Flex {
        gap: Tk.Theme.space.md
        Metric { label: "AIRCRAFT DETECTED"; value: String(radio.aircraft.length); note: "Heard within the last 60 seconds" }
        Metric { label: "POSITIONS DECODED"; value: String(radio.located); note: "Complete coordinates available to plot" }
        Metric { label: "MESSAGES / SECOND"; value: radio.messageRate.toFixed(1); note: radio.messages + " decoded messages this session" }
        Metric { label: "SEEN THIS SESSION"; value: String(radio.discovered); note: "Distinct aircraft transponder addresses" }
    }
    Tk.Flex {
        Tk.Flex.flex: 1
        gap: Tk.Theme.space.md
        Rectangle {
            color: Tk.Theme.color.canvas
            radius: Tk.Theme.radius.md
            clip: true
            Tk.Flex.flex: 1
            AircraftMapView {
                objectName: "skyPlot"
                anchors.fill: parent
            }
        }
        Tk.Flex {
            implicitWidth: 306
            Tk.Flex.shrink: 0
            direction: Tk.Flex.Column
            gap: Tk.Theme.space.md
            Tk.Label { text: "ON YOUR AIRWAVES"; font.pixelSize: Tk.Theme.font.caption; font.letterSpacing: Tk.Theme.font.trackingWide; muted: true }
            ListView {
                id: list
                objectName: "aircraftList"
                Tk.Flex.flex: 1
                clip: true
                spacing: Tk.Theme.space.sm
                model: radio.aircraft
                delegate: Tk.Button {
                    required property var modelData
                    width: ListView.view.width
                    height: Tk.Theme.size.control * 2.8
                    checked: radio.selected === modelData.hex
                    tooltip: "Select " + modelData.flight + " / " + modelData.hex.toUpperCase()
                    text: modelData.flight
                    onClicked: radio.selected = modelData.hex
                    contentItem: Tk.Flex {
                        direction: Tk.Flex.Column
                        gap: Tk.Theme.space.xs
                        Tk.Flex {
                            Tk.Label { text: modelData.flight; font.bold: true; color: Tk.Theme.color.accent; Tk.Flex.flex: 1 }
                            Tk.Label { text: modelData.seen.toFixed(0) + "s ago"; muted: true; font.pixelSize: Tk.Theme.font.caption }
                        }
                        Tk.Label { text: modelData.altitudeLabel + "  ·  " + (modelData.speed === undefined || modelData.speed === null ? "—" : Math.round(modelData.speed)) + " kt"; font.family: Tk.Theme.font.monoFamily }
                        Tk.Label { text: modelData.position ? "Position acquired" : "Acquiring position…"; muted: true; font.pixelSize: Tk.Theme.font.caption }
                    }
                }
                Tk.Label {
                    visible: list.count === 0
                    anchors.fill: parent
                    text: "Listening for aircraft…\n\nA window and a clear view of the sky can make a big difference."
                    wrapMode: Text.WordWrap
                    muted: true
                    verticalAlignment: Text.AlignTop
                }
            }
            Rectangle {
                implicitHeight: Tk.Theme.size.control * 7.2
                color: Tk.Theme.color.panel
                radius: Tk.Theme.radius.md
                Tk.Flex {
                    anchors.fill: parent
                    padding: Tk.Theme.space.md
                    direction: Tk.Flex.Column
                    gap: Tk.Theme.space.sm
                    Tk.Label { text: radio.selectedAircraft.flight || "Aircraft details"; font.pixelSize: Tk.Theme.font.title; color: Tk.Theme.color.accent }
                    Tk.Label { text: "ICAO   " + (radio.selected || "—").toUpperCase(); font.family: Tk.Theme.font.monoFamily }
                    Tk.Label { text: "SIGNAL   " + (radio.selectedAircraft.rssi === undefined ? "—" : radio.selectedAircraft.rssi.toFixed(1) + " dBFS"); font.family: Tk.Theme.font.monoFamily }
                    Tk.Label { text: radio.selectedAircraft.position ? radio.selectedAircraft.lat.toFixed(4) + "°, " + radio.selectedAircraft.lon.toFixed(4) + "°" : "Coordinates not yet decoded"; muted: true }
                    Tk.Label { text: mapSettings.configured && radio.selectedAircraft.position ? mapSettings.distanceTo(radio.selectedAircraft.lat,radio.selectedAircraft.lon).toFixed(1) + " NM · bearing " + mapSettings.bearingTo(radio.selectedAircraft.lat,radio.selectedAircraft.lon).toFixed(0) + "° true" : "Set receiver location for distance and bearing"; wrapMode: Text.WordWrap; muted: true; font.pixelSize: Tk.Theme.font.small }
                    Tk.Label { text: mapSettings.configured ? "Receiver: " + mapSettings.label : "Receiver location not set"; wrapMode: Text.WordWrap; muted: true; font.pixelSize: Tk.Theme.font.caption }
                }
            }
            Tk.Label { text: "Altitude is barometric feet (standard pressure), not height above local ground.\n1090 MHz · ADS-B / Mode S · your receiver."; wrapMode: Text.WordWrap; muted: true; font.pixelSize: Tk.Theme.font.small }
        }
    }
}
