// SPDX-License-Identifier: LGPL-3.0-or-later
import QtQuick
import QtCore
import QindaTK as Tk
import QindaSDR 1.0
Tk.Flex {
    id: view
    objectName: "espView"
    direction: Tk.Flex.Column
    gap: Tk.Theme.space.md
    property int panel: 0
    readonly property bool stream: espSdr.view === "stream"
    readonly property var modes: ["off", "nfm", "am", "usb", "lsb", "wfm"]
    function hz(value) { return value >= 1e6 ? (value / 1e6).toFixed(value % 1e6 === 0 ? 0 : 3) + " MHz" : (value / 1000).toFixed(value % 1000 === 0 ? 0 : 2) + " kHz" }
    function go(mhz) { if (!isNaN(mhz)) espSdr.tune(view.stream ? mhz : Math.round(mhz)) }
    Settings { id: display; category: "espDisplay"; property int palette: 0; property bool peakHold: false; property real smoothing: 0.3 }
    component Group: Tk.Flex {
        property string title: ""
        direction: Tk.Flex.Column
        gap: Tk.Theme.space.sm
        Tk.Label { text: parent.title; muted: true; font.pixelSize: Tk.Theme.font.caption; font.letterSpacing: Tk.Theme.font.trackingWide }
    }
    component Hint: Tk.Label { muted: true; wrapMode: Text.WordWrap; font.pixelSize: Tk.Theme.font.small }
    component Field: Tk.Flex {
        property string label: ""
        default property alias editor: host.data
        align: Tk.Flex.Center
        gap: Tk.Theme.space.sm
        Tk.Label { text: parent.label; muted: true; Tk.Flex.basis: 104; Tk.Flex.shrink: 0; elide: Text.ElideRight }
        Tk.Flex { id: host; Tk.Flex.flex: 1; align: Tk.Flex.Center; gap: Tk.Theme.space.sm }
    }
    Tk.Flex {
        gap: Tk.Theme.space.md
        Tk.Flex.shrink: 0
        Metric { label: "ESP32 CENTRE"; value: espSdr.frequency.toFixed(view.stream ? 3 : 0); note: "MHz · independent of the RTL-SDR" }
        Metric { label: view.stream ? "CONTINUOUS I/Q" : "CAPTURE SAMPLE RATE"; value: view.stream ? (espSdr.sampleRate / 1000).toFixed(1) : (espSdr.sampleRate / 1000000).toFixed(0)
            note: view.stream ? "kS/s · gap-free, filtered on the chip" : "MS/s · " + espSdr.fftBins + "-bin on-chip FFT" }
        Metric { visible: !view.stream; label: "FFT COVERAGE"; value: espSdr.coverage < 0 ? "—" : espSdr.coverage.toFixed(1) + "%"; note: "Share of received samples actually analyzed" }
        Metric { visible: view.stream; label: "CHANNEL LEVEL"; value: espSdr.listening ? espSdr.signalDb.toFixed(1) : "—"; note: espSdr.listening ? "dBFS · " + espSdr.snrDb.toFixed(0) + " dB above noise" : "Pick a listening mode to measure a channel" }
        Metric { label: "FRAMES RECEIVED"; value: String(espSdr.frames); note: espSdr.crcErrors + " failed checksum · " + espSdr.lostFrames + " missing" }
    }
    Tk.Flex {
        gap: Tk.Theme.space.sm
        Tk.Flex.shrink: 0
        Tk.ComboBox { id: ports; model: espReceiver.ports; textRole: "label"; valueRole: "path"; Tk.Flex.flex: 1; tooltip: "Use the ESP32-S3 native USB port"; placeholderText: "No USB serial ports found" }
        Tk.Button { text: "Refresh"; iconName: "refresh-cw"; onClicked: espReceiver.refreshPorts() }
        Tk.Button { objectName: "espConnect"; text: espReceiver.connected ? "Disconnect ESP32" : "Connect ESP32"; available: espReceiver.connected || espReceiver.ports.length > 0; onClicked: espReceiver.connected ? espReceiver.disconnectPort() : espReceiver.openPort(ports.currentValue) }
        Tk.Button { objectName: "espStart"; text: espSdr.running ? "Stop" : "Start"; iconName: espSdr.running ? "square" : "play"; available: espSdr.available; variant: "accent"; onClicked: espSdr.running ? espSdr.stop() : espSdr.start() }
    }
    Tk.Label { objectName: "espStatus"; text: espSdr.status; muted: true; wrapMode: Text.WordWrap; font.pixelSize: Tk.Theme.font.small; Tk.Flex.shrink: 0 }
    Tk.Flex {
        Tk.Flex.flex: 1
        gap: Tk.Theme.space.md
        Rectangle {
            Tk.Flex.flex: 1; color: Tk.Theme.color.canvas; radius: Tk.Theme.radius.md; clip: true
            SpectrumPlot {
                id: plot
                objectName: "espPlot"
                anchors.fill: parent
                role: "esp"
                source: espSdr
                accent: Tk.Theme.color.accent; foreground: Tk.Theme.color.textMuted; background: Tk.Theme.color.canvas; gridColor: Tk.Theme.color.border
                caption: view.stream ? "ESP32-S3  ·  CONTINUOUS I/Q, HOST FFT / relative dBFS" : "ESP32-S3  ·  ON-CHIP SPECTRUM / relative dBFS"
                emptyText: espSdr.status
                frozen: !espSdr.running
                channels: view.stream ? [] : espSdr.channels
                vfoHz: espSdr.listening ? espSdr.frequency * 1e6 : 0
                filterLowHz: espSdr.demod === "usb" ? 100 : espSdr.demod === "lsb" ? -100 - espSdr.listenBandwidth : -espSdr.listenBandwidth / 2
                filterHighHz: espSdr.demod === "usb" ? 100 + espSdr.listenBandwidth : espSdr.demod === "lsb" ? -100 : espSdr.listenBandwidth / 2
                colorMap: display.palette
                peakHold: display.peakHold
                smoothing: display.smoothing
                contrastDb: 50
                onTuneRequested: (mhz) => view.go(mhz)
                onPanRequested: (delta) => view.go(espSdr.frequency + delta / 1e6)
                onStepRequested: (steps) => view.go(espSdr.frequency + steps * (view.stream ? 0.025 : 1))
                onBandwidthRequested: (width) => espSdr.listenBandwidth = width
                Accessible.role: Accessible.Graphic
                Accessible.name: "ESP32 radio spectrum and waterfall centred at " + espSdr.frequency + " megahertz"
            }
        }
        Tk.Flex {
            direction: Tk.Flex.Column; implicitWidth: 336; Tk.Flex.shrink: 0; gap: Tk.Theme.space.sm
            Tk.TabStrip {
                id: tabs
                objectName: "espTabs"
                stretch: true
                model: ["View", "Front end", "Capture", "Listen"]
                onTabActivated: (index) => view.panel = index
                Binding { target: tabs; property: "currentIndex"; value: view.panel }
            }
            Tk.Scroll {
                Tk.Flex.flex: 1
                accessibleName: "ESP32 radio settings"
                Tk.Flex {
                    direction: Tk.Flex.Column
                    gap: Tk.Theme.space.md
                    paddingRight: Tk.Theme.space.md
                    Group {
                        visible: view.panel === 0
                        title: "WHAT TO LOOK AT"
                        Tk.Segmented {
                            id: viewSwitch
                            objectName: "espViewSwitch"
                            stretch: true
                            model: [{text: "Wide spectrum", tooltip: "16 to 80 MHz at once, computed on the chip. Only part of the signal is analyzed."},
                                {text: "Narrow I/Q stream", tooltip: "Up to 250 kHz, gap-free. Fine detail, listening and recording."}]
                            onActivated: (index) => espSdr.view = index === 1 ? "stream" : "spectrum"
                            Binding { target: viewSwitch; property: "currentIndex"; value: view.stream ? 1 : 0 }
                        }
                        Tk.Flex {
                            gap: Tk.Theme.space.sm
                            Tk.TextField { id: frequency; objectName: "espFrequency"; Tk.Flex.flex: 1; placeholderText: espSdr.minFrequency + "–" + espSdr.maxFrequency + " MHz"
                                validator: DoubleValidator { bottom: espSdr.minFrequency; top: espSdr.maxFrequency; decimals: 3; locale: "C"; notation: DoubleValidator.StandardNotation }
                                onAccepted: { espSdr.tune(Number(text)); text = "" }
                                Accessible.name: "ESP32 centre frequency in megahertz" }
                            Tk.Button { text: "Tune"; variant: "accent"; onClicked: { espSdr.tune(Number(frequency.text)); frequency.text = "" } }
                        }
                        Tk.Flex {
                            gap: Tk.Theme.space.xs
                            wrap: Tk.Flex.Wrap
                            Repeater {
                                model: [{name: "Wi-Fi 1", mhz: 2412}, {name: "Wi-Fi 6", mhz: 2437}, {name: "Wi-Fi 11", mhz: 2462}, {name: "BLE 37", mhz: 2402}, {name: "BLE 38", mhz: 2426}, {name: "BLE 39", mhz: 2480}, {name: "Band middle", mhz: 2442}]
                                Tk.Button { required property var modelData; small: true; text: modelData.name; checked: Math.abs(espSdr.frequency - modelData.mhz) < 0.0005; tooltip: modelData.mhz + " MHz"; onClicked: espSdr.tune(modelData.mhz) }
                            }
                        }
                        Hint { text: "Tuning works in 1 kHz steps. Reception was measured on the ESP32-S3 from about 1850 to 2750 MHz; outside 2400–2483.5 MHz it is experimental and the antenna is not matched." }
                        Field {
                            visible: !view.stream
                            label: "Span"
                            Tk.ComboBox { id: rateBox; objectName: "espRateBox"; Tk.Flex.flex: 1; model: espSdr.rates; textRole: "label"; valueRole: "value"
                                tooltip: "80 MS/s shows the whole 2.4 GHz band at once"
                                onActivated: espSdr.spectrumRate = currentValue
                                Binding { target: rateBox; property: "currentIndex"; value: espSdr.rates.findIndex(entry => entry.value === espSdr.spectrumRate) } }
                        }
                        Field {
                            visible: !view.stream
                            label: "Resolution"
                            Tk.ComboBox { id: fftBox; Tk.Flex.flex: 1; model: espSdr.fftSizes; textRole: "label"; valueRole: "value"
                                onActivated: espSdr.fftBins = currentValue
                                Binding { target: fftBox; property: "currentIndex"; value: espSdr.fftSizes.findIndex(entry => entry.value === espSdr.fftBins) } }
                        }
                        Field {
                            visible: !view.stream
                            label: "Detector"
                            Tk.Segmented { id: detector; stretch: true; Tk.Flex.flex: 1; model: [{text: "Average", tooltip: "Mean power of the FFTs in each frame"}, {text: "Maximum", tooltip: "Strongest FFT in each frame: better for brief bursts"}]
                                onActivated: (index) => espSdr.maxDetector = index === 1
                                Binding { target: detector; property: "currentIndex"; value: espSdr.maxDetector ? 1 : 0 } }
                        }
                        Field {
                            visible: view.stream
                            label: "Stream rate"
                            Tk.ComboBox { id: decimBox; objectName: "espDecimation"; Tk.Flex.flex: 1; model: espSdr.streamRates; textRole: "label"; valueRole: "value"
                                tooltip: "Width of the narrow view. 250 kS/s is the most the USB link carries without gaps."
                                onActivated: espSdr.streamDecimation = currentValue
                                Binding { target: decimBox; property: "currentIndex"; value: espSdr.streamRates.findIndex(entry => entry.value === espSdr.streamDecimation) } }
                        }
                        Field {
                            visible: view.stream
                            label: "Oscillator"
                            Tk.Switch { id: loSwitch; text: "Park 4 MHz below"; tooltip: "Keeps the radio's own oscillator leakage and low-frequency noise out of the narrow view"; onToggled: espSdr.streamOffsetLo = checked
                                Binding { target: loSwitch; property: "checked"; value: espSdr.streamOffsetLo } }
                        }
                        Field {
                            label: "DC correction"
                            Tk.Switch { id: dcSwitch; text: "Slow tracker"; tooltip: "On: slow DC tracker. Off: remove each FFT's own DC estimate."; onToggled: espSdr.dcTracking = checked
                                Binding { target: dcSwitch; property: "checked"; value: espSdr.dcTracking } }
                        }
                        Tk.Label { visible: !view.stream && espSdr.activity.length > 0; text: "WI-FI CHANNEL ACTIVITY"; muted: true; font.pixelSize: Tk.Theme.font.caption; font.letterSpacing: Tk.Theme.font.trackingWide }
                        Repeater {
                            model: view.stream ? [] : espSdr.activity
                            Tk.Flex {
                                required property var modelData
                                align: Tk.Flex.Center; gap: Tk.Theme.space.sm
                                Tk.Label { text: "Ch " + modelData.channel; muted: true; Tk.Flex.basis: 44; Tk.Flex.shrink: 0 }
                                Rectangle {
                                    Tk.Flex.flex: 1; implicitHeight: Tk.Theme.space.sm; radius: height / 2; color: Tk.Theme.color.canvas
                                    Rectangle { height: parent.height; radius: parent.radius; width: parent.width * Math.min(1, modelData.percent / 100); color: Tk.Theme.color.accent }
                                }
                                Tk.Label { text: modelData.percent.toFixed(0) + "%"; font.family: Tk.Theme.font.monoFamily; Tk.Flex.basis: 40; Tk.Flex.shrink: 0; horizontalAlignment: Text.AlignRight }
                            }
                        }
                        Hint { visible: !view.stream && espSdr.activity.length > 0; text: "Share of recent spectrum frames with energy well above the floor. Coverage is partial, so short bursts can be missed; this shows activity, not device identity." }
                    }
                    Group {
                        visible: view.panel === 1
                        title: "RECEIVER FRONT END"
                        Field {
                            label: "Gain"
                            Tk.Segmented { id: gainMode; stretch: true; Tk.Flex.flex: 1; model: [{text: "Automatic", tooltip: "The chip's own Wi-Fi gain control. It clips on strong continuous signals."}, {text: "Manual", tooltip: "Fixed gain table entry; use for strong signals"}]
                                onActivated: (index) => espSdr.manualGain = index === 1
                                Binding { target: gainMode; property: "currentIndex"; value: espSdr.manualGain ? 1 : 0 } }
                        }
                        Field {
                            label: "Gain step"
                            Tk.Slider { id: gainSlider; objectName: "espGain"; Tk.Flex.flex: 1; enabled: espSdr.manualGain && espSdr.gainMax > espSdr.gainMin; from: espSdr.gainMin; to: Math.max(espSdr.gainMin + 1, espSdr.gainMax); stepSize: 1; showValue: true
                                tooltip: "Entry in the chip's gain table. Higher is more gain; the steps are not decibels."
                                onValueModified: (v) => espSdr.gainIndex = Math.round(v)
                                Binding { target: gainSlider; property: "value"; value: espSdr.gainIndex } }
                        }
                        Field {
                            visible: espSdr.bandwidthAvailable
                            label: "Analog filter"
                            Tk.Slider { id: bwSlider; objectName: "espBandwidth"; Tk.Flex.flex: 1; from: espSdr.bandwidthMin; to: Math.max(espSdr.bandwidthMin + 1, espSdr.bandwidthMax); stepSize: 1; showValue: true; suffix: " MHz"; enabled: espSdr.bandwidth > 0
                                tooltip: "Approximate width of the analog filter ahead of the converter. Narrow it when strong signals sit just outside the view."
                                onValueModified: (v) => espSdr.bandwidth = v
                                Binding { target: bwSlider; property: "value"; value: espSdr.bandwidth > 0 ? espSdr.bandwidth : espSdr.bandwidthMax } }
                        }
                        Field {
                            visible: espSdr.bandwidthAvailable
                            label: ""
                            Tk.Switch { id: wideSwitch; text: "Widest setting"; onToggled: espSdr.bandwidth = checked ? 0 : espSdr.bandwidthMax
                                Binding { target: wideSwitch; property: "checked"; value: espSdr.bandwidth === 0 } }
                        }
                        Hint { text: "Gain is uncalibrated, so levels are relative dBFS, not received power. Settings are applied by briefly stopping and restarting the capture." }
                        Tk.Label { visible: espSdr.gpio.length > 0; text: "SPARE OUTPUT PINS"; muted: true; font.pixelSize: Tk.Theme.font.caption; font.letterSpacing: Tk.Theme.font.trackingWide }
                        Repeater {
                            model: espSdr.gpio
                            Tk.Flex {
                                id: pinRow
                                required property var modelData
                                align: Tk.Flex.Center; gap: Tk.Theme.space.sm
                                Tk.Label { text: "GPIO " + pinRow.modelData.pin; muted: true; Tk.Flex.basis: 104; Tk.Flex.shrink: 0 }
                                Tk.Segmented { id: pinState; stretch: true; Tk.Flex.flex: 1; small: true
                                    model: [{text: "Float", tooltip: "High impedance"}, {text: "Low", tooltip: "Drive 0 V"}, {text: "High", tooltip: "Drive 3.3 V"}]
                                    onActivated: (index) => espSdr.setGpio(pinRow.modelData.pin, ["Z", "0", "1"][index])
                                    Binding { target: pinState; property: "currentIndex"; value: Math.max(0, ["Z", "0", "1"].indexOf(pinRow.modelData.state)) } }
                            }
                        }
                        Hint { visible: espSdr.gpio.length > 0; text: "For antenna switches or amplifiers wired to the board. Numbers are chip GPIO numbers, not board labels. Only drive a pin you know is free; pins return to floating when the board restarts." }
                        Hint { text: (espSdr.family ? espSdr.family + " · " : "") + (espSdr.capabilities.length ? "Firmware features: " + espSdr.capabilities.join(", ") : "Connect the board to see its features.") }
                    }
                    Group {
                        visible: view.panel === 2
                        title: "RAW I/Q SNAPSHOT"
                        Field {
                            label: "Sample rate"
                            Tk.Segmented { id: capRate; stretch: true; Tk.Flex.flex: 1; model: [{text: "16 MS/s"}, {text: "40 MS/s"}, {text: "80 MS/s"}]
                                onActivated: (index) => espSdr.captureRateCode = [6, 1, 0][index]
                                Binding { target: capRate; property: "currentIndex"; value: espSdr.captureRateCode === 6 ? 0 : espSdr.captureRateCode === 1 ? 1 : 2 } }
                        }
                        Field {
                            label: "Samples"
                            Tk.Slider { id: capSamples; Tk.Flex.flex: 1; from: 256; to: espSdr.maxCaptureSamples; stepSize: 4; showValue: true
                                onValueModified: (v) => espSdr.captureSamples = Math.round(v)
                                Binding { target: capSamples; property: "value"; value: espSdr.captureSamples } }
                        }
                        Field {
                            label: "Precision"
                            Tk.Segmented { id: capBits; stretch: true; Tk.Flex.flex: 1; model: [{text: "8 bit", tooltip: "Two signed bytes per sample"}, {text: "10 bit", tooltip: "The converter's full resolution, packed 20 bits per sample"}]
                                onActivated: (index) => espSdr.captureTenBit = index === 1
                                Binding { target: capBits; property: "currentIndex"; value: espSdr.captureTenBit ? 1 : 0 } }
                        }
                        Tk.Button { objectName: "espSnapshot"; text: "Save raw I/Q snapshot"; iconName: "save"; available: espSdr.available; onClicked: espSdr.captureSnapshot(); tooltip: "Capture one burst with a verified checksum and a metadata file" }
                        Hint { text: espSdr.captureSamples + " samples, " + (espSdr.captureSamples / [80e6, 40e6, 0, 0, 0, 0, 16e6][espSdr.captureRateCode] * 1000).toFixed(3) + " ms. One burst, not a continuous recording. Viewing resumes after saving." }
                        Tk.Label { visible: espSdr.savedCapture.length > 0; text: "Saved: " + espSdr.savedCapture.split('/').pop(); muted: true; wrapMode: Text.WrapAnywhere; font.pixelSize: Tk.Theme.font.caption }
                        Tk.Button { text: "Open snapshot folder"; iconName: "folder-open"; onClicked: espSdr.openCaptures() }
                        Tk.Divider {}
                        Tk.Label { text: "CONTINUOUS RECORDING"; muted: true; font.pixelSize: Tk.Theme.font.caption; font.letterSpacing: Tk.Theme.font.trackingWide }
                        Tk.Flex {
                            gap: Tk.Theme.space.sm
                            Tk.Button { text: espSdr.recording.iqActive ? "Stop I/Q" : "Record I/Q"; iconName: espSdr.recording.iqActive ? "square" : "circle"; variant: espSdr.recording.iqActive ? "danger" : "default"; available: view.stream && espSdr.running
                                tooltip: "Record the narrow stream as standard signed 8-bit I/Q with SigMF metadata"; onClicked: espSdr.recording.iqActive ? espSdr.stopIqRecording() : espSdr.startIqRecording(60) }
                            Tk.Button { text: espSdr.recording.audioActive ? "Stop audio" : "Record audio"; iconName: espSdr.recording.audioActive ? "square" : "circle"; variant: espSdr.recording.audioActive ? "danger" : "default"; available: espSdr.listening
                                onClicked: espSdr.recording.audioActive ? espSdr.stopAudioRecording() : espSdr.startAudioRecording() }
                        }
                        Hint { text: view.stream ? (espSdr.recording.note || "I/Q recordings stop after one minute unless stopped sooner.") : "Switch to the narrow I/Q stream under View to record continuously." }
                    }
                    Group {
                        visible: view.panel === 3
                        title: "LISTEN TO THE NARROW STREAM"
                        Tk.Notice { visible: !view.stream; variant: "info"; text: "Listening uses the narrow I/Q stream. Choose it under View first." }
                        Tk.Segmented {
                            id: modeSwitch
                            objectName: "espModeSwitch"
                            stretch: true
                            enabled: view.stream
                            model: [{text: "Off"}, {text: "NFM"}, {text: "AM"}, {text: "USB"}, {text: "LSB"}, {text: "FM"}]
                            onActivated: (index) => espSdr.demod = view.modes[index]
                            Binding { target: modeSwitch; property: "currentIndex"; value: Math.max(0, view.modes.indexOf(espSdr.demod)) }
                        }
                        Field {
                            label: "Channel width"
                            Tk.Slider { id: widthSlider; Tk.Flex.flex: 1; enabled: espSdr.demod !== "off"; from: 1200; to: 200000; onValueModified: (v) => espSdr.listenBandwidth = v
                                Binding { target: widthSlider; property: "value"; value: espSdr.listenBandwidth } }
                            Tk.Label { text: espSdr.demod === "off" ? "—" : view.hz(espSdr.listenBandwidth); font.family: Tk.Theme.font.monoFamily; Tk.Flex.basis: 76; Tk.Flex.shrink: 0; horizontalAlignment: Text.AlignRight }
                        }
                        Field {
                            label: "Volume"
                            Tk.IconButton { iconName: espSdr.muted ? "volume-x" : "volume-2"; checked: espSdr.muted; tooltip: espSdr.muted ? "Unmute" : "Mute"; onClicked: espSdr.muted = !espSdr.muted }
                            Tk.Slider { id: volumeSlider; Tk.Flex.flex: 1; from: 0; to: 1.5; onValueModified: (v) => espSdr.volume = v
                                Binding { target: volumeSlider; property: "value"; value: espSdr.volume } }
                        }
                        Field {
                            label: "Squelch"
                            Tk.Switch { id: squelchSwitch; text: espSdr.squelchOpen ? "Automatic · open" : "Automatic"; tooltip: "Play only when the channel rises above the measured noise"; onToggled: espSdr.squelch = checked
                                Binding { target: squelchSwitch; property: "checked"; value: espSdr.squelch } }
                        }
                        Hint { text: "The tuned frequency is the centre of the view. Most 2.4 GHz traffic is wideband digital and cannot be heard; this is for narrowband signals such as amateur 13 cm links and test transmitters." }
                    }
                    Tk.Divider {}
                    Field {
                        label: "Colours"
                        Tk.ComboBox { id: paletteBox; Tk.Flex.flex: 1; model: plot.paletteNames; onActivated: display.palette = currentIndex
                            Binding { target: paletteBox; property: "currentIndex"; value: display.palette } }
                    }
                    Tk.Flex {
                        gap: Tk.Theme.space.sm
                        Tk.Button { text: "Peak hold"; checked: display.peakHold; onClicked: { display.peakHold = !display.peakHold; if (!display.peakHold) plot.clearPeaks() } }
                        Tk.IconButton { iconName: "zoom-out"; tooltip: "Zoom out"; onClicked: plot.zoomBy(1 / 1.6) }
                        Tk.IconButton { iconName: "zoom-in"; tooltip: "Zoom in"; onClicked: plot.zoomBy(1.6) }
                        Tk.IconButton { iconName: "maximize"; tooltip: "Show the whole span"; onClicked: plot.resetView() }
                    }
                    Hint { text: "Laptop Bluetooth keeps logging drone IDs while the ESP32 runs this firmware." }
                }
            }
        }
    }
}
