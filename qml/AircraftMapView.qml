// SPDX-License-Identifier: LGPL-3.0-or-later
import QtQuick
import QindaTK as Tk
import QindaSDR 1.0
Item {
    id: root
    property bool editingLocation: false
    AircraftMap {
        id: map
        objectName: "aircraftMap"
        anchors.fill: parent
        receiver: radio
        settings: mapSettings
        accent: Tk.Theme.color.accent
        foreground: Tk.Theme.color.text
        labelBackground: Tk.Theme.alpha(Tk.Theme.color.panel, 0.92)
        backgroundColor: Tk.Theme.color.canvas
        gridColor: Tk.Theme.color.divider
        gridWidth: Tk.Theme.size.border
        Accessible.role: Accessible.Graphic
        Accessible.name: "Aircraft on geographic map, " + radio.located + " positions. " + (mapSettings.configured ? "Receiver: " + mapSettings.label : "Receiver location not set")
    }
    Rectangle {
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
        anchors.margins: Tk.Theme.space.sm
        height: tools.implicitHeight + Tk.Theme.space.sm * 2
        color: Tk.Theme.alpha(Tk.Theme.color.panel,0.94)
        radius: Tk.Theme.radius.sm
        Tk.Flex {
            id: tools
            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
            anchors.margins: Tk.Theme.space.sm
            gap: Tk.Theme.space.xs
            align: Tk.Flex.Center
            Tk.Button { text: "+"; small: true; tooltip: "Zoom in"; onClicked: map.zoomAt(2,map.width/2,map.height/2) }
            Tk.Button { text: "−"; small: true; tooltip: "Zoom out"; onClicked: map.zoomAt(0.5,map.width/2,map.height/2) }
            Tk.Button { text: "Receiver"; small: true; available: mapSettings.configured; tooltip: "Center map on the SDR receiver"; onClicked: map.centerReceiver() }
            Tk.Button { text: "Fit aircraft"; small: true; tooltip: "Fit current aircraft and receiver in the map"; onClicked: map.fitAircraft() }
            Tk.Button { text: "Location"; small: true; checked: root.editingLocation; tooltip: "Set the receiver's latitude and longitude"; onClicked: root.editingLocation = !root.editingLocation }
            Tk.Spacer {}
            Tk.Button { text: mapSettings.online ? "Map online" : "Cached map"; small: true; checked: mapSettings.online; tooltip: "Enable or pause visible map tile downloads"; onClicked: mapSettings.online = !mapSettings.online }
            Tk.Button { text: "↻"; small: true; tooltip: "Retry unavailable map tiles"; onClicked: map.retryTiles() }
        }
    }
    Rectangle {
        anchors.left: parent.left; anchors.right: parent.right
        anchors.top: parent.top; anchors.topMargin: Tk.Theme.size.control * 2.1
        anchors.margins: Tk.Theme.space.sm
        height: fields.implicitHeight + Tk.Theme.space.md * 2
        visible: root.editingLocation
        color: Tk.Theme.color.panel
        radius: Tk.Theme.radius.md
        Tk.Flex {
            id: fields
            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
            anchors.margins: Tk.Theme.space.md
            direction: Tk.Flex.Column
            gap: Tk.Theme.space.sm
            Tk.Label { text: "SDR RECEIVER LOCATION"; muted: true; font.pixelSize: Tk.Theme.font.caption }
            Tk.Flex {
                gap: Tk.Theme.space.sm
                Tk.TextField { id: latitude; Tk.Flex.flex: 1; text: mapSettings.configured ? mapSettings.latitude.toFixed(6) : ""; placeholderText: "Latitude"; tooltip: "Receiver latitude in decimal degrees"; validator: DoubleValidator { bottom: -90; top: 90; decimals: 8; locale: "C" } }
                Tk.TextField { id: longitude; Tk.Flex.flex: 1; text: mapSettings.configured ? mapSettings.longitude.toFixed(6) : ""; placeholderText: "Longitude"; tooltip: "Receiver longitude in decimal degrees"; validator: DoubleValidator { bottom: -180; top: 180; decimals: 8; locale: "C" } }
                Tk.Button { text: "Use map center"; onClicked: { latitude.text = map.centerLatitude.toFixed(6); longitude.text = map.centerLongitude.toFixed(6) } tooltip: "Use the current map center as the receiver position" }
            }
            Tk.Flex {
                gap: Tk.Theme.space.sm
                Tk.TextField { id: locationName; Tk.Flex.flex: 1; text: mapSettings.label; placeholderText: "Location label"; tooltip: "Local label for this receiver" }
                Tk.Button { text: "Save location"; variant: "accent"; available: latitude.text.trim().length > 0 && longitude.text.trim().length > 0; onClicked: { if (mapSettings.setLocation(Number(latitude.text),Number(longitude.text),locationName.text)) root.editingLocation = false } }
            }
            Tk.Label { text: mapSettings.error || "Saved on this computer. The map provider receives requests for the visible map area."; wrapMode: Text.WordWrap; muted: true; font.pixelSize: Tk.Theme.font.caption }
        }
    }
    Rectangle {
        anchors.right: parent.right; anchors.bottom: parent.bottom
        anchors.margins: Tk.Theme.space.sm
        width: attribution.implicitWidth + Tk.Theme.space.sm * 2
        height: attribution.implicitHeight + Tk.Theme.space.sm * 2
        color: Tk.Theme.alpha(Tk.Theme.color.panel,0.94)
        radius: Tk.Theme.radius.sm
        Tk.Label {
            id: attribution; anchors.centerIn: parent
            text: '<a href="https://www.openstreetmap.org/copyright" style="color:' + Tk.Theme.color.accent + '">' + map.attribution + '</a>'
            textFormat: Text.RichText
            linkColor: Tk.Theme.color.accent
            font.pixelSize: Tk.Theme.font.caption
            onLinkActivated: function(link) { Qt.openUrlExternally(link) }
        }
    }
    Rectangle {
        anchors.left: parent.left; anchors.top: parent.top
        anchors.leftMargin: Tk.Theme.space.md; anchors.topMargin: Tk.Theme.size.control * 2
        visible: !root.editingLocation
        width: status.implicitWidth + Tk.Theme.space.sm * 2
        height: status.implicitHeight + Tk.Theme.space.xs * 2
        color: Tk.Theme.alpha(Tk.Theme.color.panel,0.9)
        radius: Tk.Theme.radius.sm
        Tk.Label { id: status; anchors.centerIn: parent; text: map.mapStatus; muted: true; font.pixelSize: Tk.Theme.font.caption }
    }
}
