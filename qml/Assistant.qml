// SPDX-License-Identifier: LGPL-3.0-or-later
import QtQuick
import QindaTK as Tk
Rectangle {
    id: panel
    objectName: "assistantPanel"
    signal closeRequested()
    property bool showSettings: !assistant.configured
    color: Tk.Theme.color.panel
    radius: Tk.Theme.radius.md
    function submit() {
        if (!input.text.trim().length || assistant.busy) return
        assistant.ask(input.text)
        input.text = ""
    }
    component Hint: Tk.Label { muted: true; wrapMode: Text.WordWrap; font.pixelSize: Tk.Theme.font.small }
    Tk.Flex {
        anchors.fill: parent
        padding: Tk.Theme.space.md
        direction: Tk.Flex.Column
        gap: Tk.Theme.space.sm
        Tk.Flex {
            align: Tk.Flex.Center
            gap: Tk.Theme.space.xs
            Tk.Label { text: "ASSISTANT"; muted: true; font.pixelSize: Tk.Theme.font.caption; font.letterSpacing: Tk.Theme.font.trackingWide }
            Tk.Spacer {}
            Tk.Label { objectName: "assistantCost"; visible: assistant.sessionTokens > 0; text: "about $" + assistant.sessionCost.toFixed(3); muted: true; font.pixelSize: Tk.Theme.font.caption
                Accessible.name: "Estimated cost this session " + assistant.sessionCost.toFixed(3) + " dollars" }
            Tk.IconButton { iconName: "settings"; checked: panel.showSettings; tooltip: "Assistant settings and API key"; onClicked: panel.showSettings = !panel.showSettings }
            Tk.IconButton { iconName: "trash-2"; tooltip: "Start a new conversation"; onClicked: assistant.clear() }
            Tk.IconButton { iconName: "x"; tooltip: "Close the assistant (Ctrl+K)"; onClicked: panel.closeRequested() }
        }
        Tk.Flex {
            visible: panel.showSettings
            objectName: "assistantSettings"
            direction: Tk.Flex.Column
            gap: Tk.Theme.space.sm
            Tk.Notice {
                visible: !assistant.configured
                variant: "info"
                title: "Connect your Anthropic API key"
                text: "Paste a key from console.anthropic.com. It is stored only on this computer, readable only by you, and sent only to api.anthropic.com."
            }
            Tk.Flex {
                gap: Tk.Theme.space.sm
                Tk.TextField {
                    id: keyField
                    objectName: "assistantKeyField"
                    Tk.Flex.flex: 1
                    echoMode: TextInput.Password
                    placeholderText: assistant.configured ? "Replace the key…" : "sk-ant-…"
                    Accessible.name: "Anthropic API key"
                    onAccepted: if (assistant.saveKey(text)) { text = ""; panel.showSettings = false }
                }
                Tk.Button { text: "Save key"; variant: "accent"; available: keyField.text.length > 0; onClicked: if (assistant.saveKey(keyField.text)) { keyField.text = ""; panel.showSettings = false } }
            }
            Tk.Flex {
                visible: assistant.configured
                align: Tk.Flex.Center
                gap: Tk.Theme.space.sm
                Hint { text: "Key in use: " + assistant.keySource; Tk.Flex.flex: 1 }
                Tk.Button { text: "Forget saved key"; small: true; variant: "ghost"; onClicked: assistant.forgetKey() }
            }
            Tk.Flex {
                align: Tk.Flex.Center
                gap: Tk.Theme.space.sm
                Tk.Label { text: "Model"; muted: true; Tk.Flex.basis: 64; Tk.Flex.shrink: 0 }
                Tk.ComboBox { id: modelBox; objectName: "assistantModel"; Tk.Flex.flex: 1; model: assistant.models; textRole: "label"; valueRole: "value"
                    tooltip: "Changing the model starts a new conversation"
                    onActivated: assistant.model = currentValue
                    Binding { target: modelBox; property: "currentIndex"; value: assistant.models.findIndex(entry => entry.value === assistant.model) } }
            }
            Tk.Flex {
                align: Tk.Flex.Center
                gap: Tk.Theme.space.sm
                Tk.Label { text: "Effort"; muted: true; Tk.Flex.basis: 64; Tk.Flex.shrink: 0 }
                Tk.Segmented { id: effortBox; stretch: true; Tk.Flex.flex: 1
                    model: [{text: "Quick", tooltip: "Fastest and cheapest"}, {text: "Balanced", tooltip: "Recommended"}, {text: "Thorough", tooltip: "Thinks longer; costs more"}]
                    onActivated: (index) => assistant.effort = ["low", "medium", "high"][index]
                    Binding { target: effortBox; property: "currentIndex"; value: Math.max(0, ["low", "medium", "high"].indexOf(assistant.effort)) } }
            }
            Tk.Switch { id: pictureSwitch; text: "Let it see the spectrum display"; tooltip: "Sends a picture of the spectrum and waterfall when the assistant asks to look at a signal"; onToggled: assistant.sendPictures = checked
                Binding { target: pictureSwitch; property: "checked"; value: assistant.sendPictures } }
            Hint { text: "When you send a message, your words, the radio's settings and measurements, decoded text and (if allowed) a picture of the spectrum go to Anthropic to produce the answer. Nothing is sent otherwise. It can tune, listen, scan and record; it cannot transmit, flash firmware, switch antenna power or drive GPIO pins." }
            Hint { visible: assistant.totalCost > 0; text: "Estimated total spent from this app: $" + assistant.totalCost.toFixed(2) + ". The figure is an estimate from token counts; your Anthropic console has the exact amount." }
            Tk.Divider {}
        }
        ListView {
            id: transcript
            objectName: "assistantTranscript"
            Tk.Flex.flex: 1
            clip: true
            spacing: Tk.Theme.space.sm
            model: assistant.messages
            onCountChanged: Qt.callLater(positionViewAtEnd)
            delegate: Item {
                id: row
                required property var modelData
                readonly property bool mine: modelData.role === "user"
                readonly property bool minor: modelData.role === "tool" || modelData.role === "notice"
                width: ListView.view.width
                implicitHeight: bubble.implicitHeight
                Rectangle {
                    id: bubble
                    anchors.right: row.mine ? parent.right : undefined
                    anchors.left: row.mine ? undefined : parent.left
                    width: row.minor ? parent.width : Math.min(parent.width, Math.max(120, body.implicitWidth + Tk.Theme.space.md * 2))
                    implicitHeight: body.implicitHeight + (row.minor ? Tk.Theme.space.xs : Tk.Theme.space.md) * 2
                    radius: Tk.Theme.radius.md
                    color: row.minor ? "transparent" : row.mine ? Tk.Theme.color.controlActiveBg : Tk.Theme.color.surface
                    Tk.Label {
                        id: body
                        anchors.fill: parent
                        anchors.margins: row.minor ? Tk.Theme.space.xs : Tk.Theme.space.md
                        text: (row.modelData.role === "tool" ? "▸ " : "") + row.modelData.text
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        selectable: !row.minor
                        muted: row.minor
                        color: row.modelData.role === "notice" ? Tk.Theme.color.warning : row.minor ? Tk.Theme.color.textMuted : Tk.Theme.color.text
                        font.pixelSize: row.minor ? Tk.Theme.font.small : Tk.Theme.font.body
                        Accessible.name: (row.mine ? "You: " : row.modelData.role === "assistant" ? "Assistant: " : "") + row.modelData.text
                    }
                }
            }
            Tk.Flex {
                anchors.fill: parent
                visible: transcript.count === 0
                direction: Tk.Flex.Column
                gap: Tk.Theme.space.sm
                Tk.Label { text: "Ask in plain words"; font.pixelSize: Tk.Theme.font.title }
                Hint { text: "The assistant can work the radio for you and explain what it finds. It reports only what this receiver actually measured or decoded." }
                Repeater {
                    model: ["What am I hearing right now?", "Find me something interesting to listen to", "Play the local weather radio", "What is active on this band?", "Why is the signal noisy, and can you fix it?", "Show me how busy the Wi-Fi band is"]
                    Tk.Button { required property string modelData; text: modelData; available: assistant.configured && !assistant.busy; tooltip: "Send this question"; onClicked: index === 0 ? assistant.identify() : assistant.ask(modelData); required property int index }
                }
            }
        }
        Tk.Flex {
            align: Tk.Flex.Center
            gap: Tk.Theme.space.sm
            Tk.Spinner { visible: assistant.busy; running: assistant.busy }
            Tk.Label { objectName: "assistantStatus"; text: assistant.status; muted: true; font.pixelSize: Tk.Theme.font.small; Tk.Flex.flex: 1; elide: Text.ElideRight }
            Tk.Button { visible: assistant.busy; text: "Stop"; small: true; onClicked: assistant.cancel() }
        }
        Tk.Flex {
            gap: Tk.Theme.space.sm
            Tk.TextField {
                id: input
                objectName: "assistantInput"
                Tk.Flex.flex: 1
                enabled: assistant.configured
                placeholderText: assistant.configured ? "Ask, or tell the radio what to do…" : "Add an API key to start"
                Accessible.name: "Message to the assistant"
                onAccepted: panel.submit()
            }
            Tk.Button { objectName: "assistantSend"; text: "Send"; iconName: "send"; variant: "accent"; available: assistant.configured && !assistant.busy && input.text.trim().length > 0; onClicked: panel.submit() }
        }
    }
}
