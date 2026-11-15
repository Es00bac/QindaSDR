// SPDX-License-Identifier: LGPL-3.0-or-later
import QtQuick
import QtCore
import QindaTK as Tk
import QindaSDR 1.0
Tk.Flex {
    id: view
    objectName: "radioView"
    direction: Tk.Flex.Column
    gap: Tk.Theme.space.md
    readonly property var panels: ["listen", "tuner", "display", "signals", "decoders", "memory"]
    property int panel: Math.max(0, panels.indexOf(initialPanel))
    readonly property var modes: ["off", "wfm", "nfm", "am", "usb", "lsb", "cw"]
    readonly property bool listening: radio.demod !== "off"
    // Below this width (a small window, or the assistant open beside it) the
    // tuning bar takes two rows and the settings panel folds away.
    readonly property bool compact: width < 1180
    property bool sidebarWanted: true
    readonly property bool sidebarShown: compact ? sidebarWanted && width >= 900 && sidebarPinned : sidebarWanted
    property bool sidebarPinned: initialPanel.length > 0
    onPanelChanged: if (compact) sidebarPinned = true
    property var foundSignals: []
    // "162.55", "162.55 MHz", "7200k", "1090000000 Hz" and "433,92" are all accepted.
    function parseFrequency(text) {
        const m = String(text).trim().toLowerCase().replace(",", ".").match(/^([0-9]*\.?[0-9]+)\s*(hz|k|khz|m|mhz|g|ghz)?$/)
        if (!m) return NaN
        const value = Number(m[1]), unit = m[2] || ""
        if (unit === "hz") return value / 1e6
        if (unit.startsWith("k")) return value / 1e3
        if (unit.startsWith("g")) return value * 1e3
        return value
    }
    function hz(value) { return value >= 1e6 ? (value / 1e6).toFixed(3) + " MHz" : value >= 1000 ? (value / 1000).toFixed(value % 1000 === 0 ? 0 : 2) + " kHz" : value.toFixed(0) + " Hz" }
    function goTo(text) {
        const mhz = parseFrequency(text)
        if (isNaN(mhz)) { goField.error = true; return }
        goField.error = false
        radio.setVfo(mhz)
        goField.text = ""
    }
    Settings {
        id: display
        category: "display"
        property int palette: 0
        property bool peakHold: false
        property bool autoRange: true
        property real referenceDb: -10
        property real rangeDb: 90
        property real contrastDb: 45
        property real smoothing: 0.5
        property int waterfallSpeed: 25
        property bool showBands: true
        property real split: 0.36
    }
    component PanelBox: Rectangle {
        default property alias content: inner.data
        property string title: ""
        color: Tk.Theme.color.panel
        radius: Tk.Theme.radius.md
        implicitHeight: Tk.Theme.size.control * (view.compact ? 4.5 : 5.1)
        Tk.Flex.basis: view.compact ? (view.width - Tk.Theme.space.md) / 2 - 1 : 0
        Tk.Flex {
            id: inner
            anchors.fill: parent
            padding: Tk.Theme.space.md
            direction: Tk.Flex.Column
            gap: Tk.Theme.space.xs
            Tk.Label { text: parent.parent.title; muted: true; font.pixelSize: Tk.Theme.font.caption; font.letterSpacing: Tk.Theme.font.trackingWide }
        }
    }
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

    // ---- tuning bar ---------------------------------------------------------
    Tk.Flex {
        gap: Tk.Theme.space.md
        wrap: view.compact ? Tk.Flex.Wrap : Tk.Flex.NoWrap
        Tk.Flex.shrink: 0
        PanelBox {
            title: "TUNED FREQUENCY"
            Tk.Flex.flex: 1.25
            Tk.Flex {
                align: Tk.Flex.Center
                gap: Tk.Theme.space.sm
                Tk.IconButton { objectName: "stepDown"; iconName: "chevron-left"; tooltip: "Tune down one step (" + view.hz(radio.step) + ")"; onClicked: radio.nudge(-1) }
                Tk.Label {
                    objectName: "tunedFrequency"
                    text: radio.vfo.toFixed(4)
                    font.pixelSize: Tk.Theme.font.display * 1.45
                    font.family: Tk.Theme.font.monoFamily
                    color: Tk.Theme.color.accent
                    Accessible.name: "Tuned frequency " + radio.vfo.toFixed(4) + " megahertz"
                }
                Tk.Label { text: "MHz"; muted: true }
                Tk.IconButton { objectName: "stepUp"; iconName: "chevron-right"; tooltip: "Tune up one step (" + view.hz(radio.step) + ")"; onClicked: radio.nudge(1) }
                Tk.Spacer {}
            }
            Tk.Flex {
                gap: Tk.Theme.space.sm
                Tk.TextField {
                    id: goField
                    objectName: "frequencyField"
                    Tk.Flex.flex: 1
                    placeholderText: "Go to… 101.1, 162.55 MHz, 7200k"
                    tooltip: "Type a frequency and press Enter. Plain numbers are megahertz."
                    Accessible.name: "Go to frequency"
                    onAccepted: view.goTo(text)
                    onTextEdited: error = false
                }
                Tk.Button { text: "Tune"; variant: "accent"; tooltip: "Tune to the typed frequency"; onClicked: view.goTo(goField.text) }
            }
            Tk.Label {
                objectName: "bandLine"
                text: (radio.band.name || "No band plan entry") + (radio.rds.name ? "  ·  " + radio.rds.name : "") + (radio.rds.callSign ? "  ·  " + radio.rds.callSign : "")
                muted: true; font.pixelSize: Tk.Theme.font.small; elide: Text.ElideRight
            }
        }
        PanelBox {
            title: "LISTENING MODE"
            Tk.Flex.flex: 1.35
            Tk.Segmented {
                id: modeSwitch
                objectName: "modeSwitch"
                stretch: true
                model: [
                    {text: "Off", tooltip: "Spectrum only, no audio"}, {text: "FM", tooltip: "Broadcast FM, stereo and station data"},
                    {text: "NFM", tooltip: "Narrow FM: two-way radio, weather, amateur"}, {text: "AM", tooltip: "Aircraft, medium wave, shortwave"},
                    {text: "USB", tooltip: "Upper sideband"}, {text: "LSB", tooltip: "Lower sideband"}, {text: "CW", tooltip: "Morse carrier with an audio pitch"}]
                onActivated: (index) => radio.demod = view.modes[index]
                Binding { target: modeSwitch; property: "currentIndex"; value: Math.max(0, view.modes.indexOf(radio.demod)) }
            }
            Field {
                label: "Channel width"
                Tk.Slider {
                    id: widthSlider
                    objectName: "bandwidthSlider"
                    Tk.Flex.flex: 1
                    enabled: view.listening
                    from: radio.bandwidthMin; to: Math.max(radio.bandwidthMax, radio.bandwidthMin + 1)
                    tooltip: "Width of the filter around the tuned signal. Drag the shaded edges on the plot too."
                    onValueModified: (v) => radio.bandwidth = v
                    Binding { target: widthSlider; property: "value"; value: radio.bandwidth }
                }
                Tk.Label { text: view.listening ? view.hz(radio.bandwidth) : "—"; font.family: Tk.Theme.font.monoFamily; Tk.Flex.basis: 76; Tk.Flex.shrink: 0; horizontalAlignment: Text.AlignRight }
            }
            Tk.Flex {
                align: Tk.Flex.Center
                gap: Tk.Theme.space.sm
                Tk.Switch {
                    id: autoModeSwitch
                    text: view.compact ? "Auto mode" : "Pick mode from band"
                    tooltip: "When you tune into a different band, choose its usual mode, width and step automatically"
                    onToggled: radio.autoMode = checked
                    Binding { target: autoModeSwitch; property: "checked"; value: radio.autoMode }
                }
                Tk.Spacer {}
                Tk.Label { text: "Step"; muted: true }
                Tk.ComboBox {
                    id: stepBox
                    objectName: "stepBox"
                    implicitWidth: 104
                    tooltip: "How far the arrows, the mouse wheel and the arrow keys move the tuning"
                    model: [10, 100, 500, 1000, 5000, 6250, 7500, 10000, 12500, 15000, 25000, 50000, 100000, 200000, 1000000].map(v => ({text: view.hz(v), value: v}))
                    textRole: "text"; valueRole: "value"
                    onActivated: radio.step = currentValue
                    Binding { target: stepBox; property: "currentIndex"; value: stepBox.model.findIndex(entry => entry.value === radio.step) }
                    displayText: view.hz(radio.step)
                }
            }
        }
        PanelBox {
            title: "SIGNAL"
            Tk.Flex.flex: 1
            Rectangle {
                objectName: "signalMeter"
                implicitHeight: Tk.Theme.space.md
                radius: height / 2
                color: Tk.Theme.color.canvas
                Accessible.role: Accessible.ProgressBar
                Accessible.name: view.listening ? "Signal " + radio.signalDb.toFixed(0) + " dBFS, " + radio.snrDb.toFixed(0) + " decibels above noise" : "No channel selected"
                Rectangle {
                    height: parent.height; radius: parent.radius
                    width: parent.width * (view.listening && radio.running ? Math.max(0, Math.min(1, (radio.signalDb + 100) / 100)) : 0)
                    color: radio.overload > 1 ? Tk.Theme.color.danger : radio.squelchOpen ? Tk.Theme.color.success : Tk.Theme.color.accent
                }
                Rectangle {
                    visible: view.listening && radio.running && radio.noiseDb > -119
                    x: parent.width * Math.max(0, Math.min(1, (radio.noiseDb + 100) / 100)); width: 2; height: parent.height
                    color: Tk.Theme.color.text
                }
            }
            Tk.Label {
                objectName: "signalReadout"
                text: !radio.running ? "Receiver stopped" : !view.listening ? "Strongest " + (radio.peakPower > -120 ? radio.peakPower.toFixed(1) + " dBFS at " + radio.peakFrequency.toFixed(3) : "—")
                    : radio.signalDb.toFixed(1) + " dBFS  ·  " + radio.snrDb.toFixed(0) + " dB above noise"
                font.family: Tk.Theme.font.monoFamily; elide: Text.ElideRight
            }
            Tk.Flex {
                gap: Tk.Theme.space.xs
                wrap: Tk.Flex.Wrap
                Tk.Badge { visible: view.listening && radio.running; text: radio.squelchOpen ? "AUDIO OPEN" : "SQUELCHED"; variant: radio.squelchOpen ? "success" : "default" }
                Tk.Badge { visible: radio.stereoLocked && radio.demod === "wfm"; text: "STEREO"; variant: "accent" }
                Tk.Badge { visible: radio.rds.synced === true; text: "RDS"; variant: "accent" }
                Tk.Badge { visible: radio.overload > 1; text: "OVERLOAD " + radio.overload.toFixed(0) + "%"; variant: "danger"; tooltip: "The converter is clipping. Lower the gain." }
                Tk.Badge { visible: radio.lostBlocks > 0; text: radio.lostBlocks + " LOST"; variant: "warning"; tooltip: "Sample blocks that could not be processed in time" }
            }
            Hint { visible: !view.compact; text: "Relative to the converter's full scale, not calibrated power. The white mark is the noise level." }
        }
        PanelBox {
            title: "AUDIO"
            Tk.Flex.flex: 0.9
            Tk.Flex {
                align: Tk.Flex.Center
                gap: Tk.Theme.space.sm
                Tk.IconButton { objectName: "muteButton"; iconName: radio.muted ? "volume-x" : "volume-2"; checked: radio.muted; tooltip: radio.muted ? "Unmute" : "Mute"; onClicked: radio.muted = !radio.muted }
                Tk.Slider {
                    id: volumeSlider
                    objectName: "volumeSlider"
                    Tk.Flex.flex: 1
                    from: 0; to: 1.5
                    tooltip: "Volume"
                    onValueModified: (v) => radio.volume = v
                    Binding { target: volumeSlider; property: "value"; value: radio.volume }
                }
            }
            Tk.Segmented {
                id: squelchSwitch
                objectName: "squelchSwitch"
                stretch: true
                model: [{text: "Open", tooltip: "Squelch off: always play, including noise"}, {text: "Auto", tooltip: "Play only when a signal rises above the measured noise"},
                    {text: "Level", tooltip: "Play when the signal exceeds a level you set"}]
                onActivated: (index) => radio.squelchMode = index
                Binding { target: squelchSwitch; property: "currentIndex"; value: radio.squelchMode }
            }
            Tk.Slider {
                id: squelchSlider
                visible: radio.squelchMode > 0
                from: radio.squelchMode === 1 ? 3 : -110; to: radio.squelchMode === 1 ? 40 : 0
                showValue: true; decimals: 0; suffix: radio.squelchMode === 1 ? " dB over noise" : " dBFS"
                tooltip: radio.squelchMode === 1 ? "How far above the noise a signal must be" : "Signal level that opens the audio"
                onValueModified: (v) => { if (radio.squelchMode === 1) radio.squelchMargin = v; else radio.squelchLevel = v }
                Binding { target: squelchSlider; property: "value"; value: radio.squelchMode === 1 ? radio.squelchMargin : radio.squelchLevel }
            }
            Hint { text: audioOutput.status; elide: Text.ElideRight; wrapMode: Text.NoWrap }
        }
    }

    // ---- plot toolbar -------------------------------------------------------
    Tk.Flex {
        align: Tk.Flex.Center
        gap: Tk.Theme.space.sm
        Tk.Flex.shrink: 0
        Tk.Button { objectName: "seekDown"; text: "Seek"; iconName: "skip-back"; tooltip: "Find the next signal below this one in the band"; onClicked: scanner.seek(-1) }
        Tk.Button { objectName: "seekUp"; text: "Seek"; iconName: "skip-forward"; tooltip: "Find the next signal above this one in the band"; onClicked: scanner.seek(1) }
        Tk.Button {
            objectName: "scanButton"
            text: scanner.active ? "Stop " + scanner.task : "Scan band"
            variant: scanner.active ? "outline" : "default"
            iconName: scanner.active ? "square" : "search"
            available: scanner.active || radio.band.name !== undefined
            tooltip: scanner.active ? "Stop scanning" : "Step through this band, pausing wherever something is transmitting"
            onClicked: scanner.active ? scanner.stop() : scanner.scan(radio.band.low, radio.band.high)
        }
        Tk.Label { objectName: "scannerStatus"; text: scanner.status; muted: true; Tk.Flex.flex: 1; elide: Text.ElideRight }
        Tk.Label { visible: plot.hovering; text: plot.hoverMhz.toFixed(4) + " MHz  " + plot.hoverDb.toFixed(1) + " dBFS"; font.family: Tk.Theme.font.monoFamily; muted: true }
        Tk.IconButton { iconName: "zoom-out"; tooltip: "Zoom out (Ctrl + wheel, or −)"; onClicked: plot.zoomBy(1 / 1.6) }
        Tk.IconButton { iconName: "zoom-in"; tooltip: "Zoom in (Ctrl + wheel, or +)"; onClicked: plot.zoomBy(1.6) }
        Tk.IconButton { iconName: "maximize"; tooltip: "Show the whole captured span (Home)"; onClicked: plot.resetView() }
        Tk.Button { text: "Peak hold"; checked: display.peakHold; tooltip: "Keep the highest level seen in every bin"; onClicked: { display.peakHold = !display.peakHold; if (!display.peakHold) plot.clearPeaks() } }
        Tk.Button { text: "Centre here"; tooltip: "Move the capture centre to the tuned frequency"; onClicked: radio.tune(radio.vfo) }
        Tk.Button { text: "Bookmark"; iconName: "bookmark"; tooltip: "Save the tuned frequency"; onClicked: { bookmarks.add(radio.rds.name || radio.band.name || "", radio.vfo, radio.demod, radio.bandwidth); view.panel = 5 } }
        Tk.IconButton {
            objectName: "sidebarToggle"
            iconName: "sliders-horizontal"
            checked: view.sidebarShown
            tooltip: view.sidebarShown ? "Hide the settings panel" : "Show the settings panel"
            onClicked: { if (view.compact) view.sidebarPinned = !view.sidebarPinned; else view.sidebarWanted = !view.sidebarWanted }
        }
    }

    // ---- plot and side panel ------------------------------------------------
    Tk.Flex {
        Tk.Flex.flex: 1
        gap: Tk.Theme.space.md
        Rectangle {
            Tk.Flex.flex: 1
            color: Tk.Theme.color.canvas
            radius: Tk.Theme.radius.md
            clip: true
            SpectrumPlot {
                id: plot
                objectName: "spectrumPlot"
                anchors.fill: parent
                role: "rtl"
                source: radio
                accent: Tk.Theme.color.accent
                background: Tk.Theme.color.canvas
                foreground: Tk.Theme.color.textMuted
                gridColor: Tk.Theme.color.border
                caption: "RTL-SDR  ·  FFT POWER / dBFS  ·  " + (radio.sampleRate / 1e6) + " MHz span, " + radio.fftSize + " bins"
                emptyText: radio.running ? "Waiting for I/Q samples from the receiver" : "Receiver stopped.\nPress Start RTL-SDR, or pick something under Listen."
                frozen: !radio.running
                vfoHz: radio.vfo * 1e6
                filterLowHz: !view.listening ? 0 : radio.demod === "usb" ? 100 : radio.demod === "lsb" ? -100 - radio.bandwidth : -radio.bandwidth / 2
                filterHighHz: !view.listening ? 0 : radio.demod === "usb" ? 100 + radio.bandwidth : radio.demod === "lsb" ? -100 : radio.bandwidth / 2
                markers: bookmarks.items
                colorMap: display.palette
                peakHold: display.peakHold
                autoRange: display.autoRange
                referenceDb: display.referenceDb
                rangeDb: display.rangeDb
                contrastDb: display.contrastDb
                smoothing: display.smoothing
                waterfallSpeed: display.waterfallSpeed
                showBands: display.showBands
                split: display.split
                onTuneRequested: (mhz) => radio.clickTune(mhz)
                onPanRequested: (delta) => radio.pan(delta)
                onStepRequested: (steps) => radio.nudge(steps)
                onBandwidthRequested: (width) => radio.bandwidth = width
                Accessible.role: Accessible.Graphic
                Accessible.name: "Live radio spectrum and waterfall centred at " + radio.frequency.toFixed(3) + " megahertz, tuned to " + radio.vfo.toFixed(4)
                Accessible.description: "Click to tune, drag to move the view, wheel or arrow keys to step, control and wheel to zoom"
            }
        }
        Tk.Flex {
            visible: view.sidebarShown
            implicitWidth: 336
            Tk.Flex.shrink: 0
            direction: Tk.Flex.Column
            gap: Tk.Theme.space.sm
            Tk.TabStrip {
                id: tabs
                objectName: "panelTabs"
                stretch: true
                model: ["Listen", "Tuner", "Display", "Signals", "Decode", "Memory"]
                onTabActivated: (index) => view.panel = index
                Binding { target: tabs; property: "currentIndex"; value: view.panel }
            }
            Tk.Scroll {
                Tk.Flex.flex: 1
                accessibleName: "Radio settings"
                Tk.Flex {
                    direction: Tk.Flex.Column
                    gap: Tk.Theme.space.md
                    paddingRight: Tk.Theme.space.md

                    // Listen: one-step setups for the common things people want to hear.
                    Group {
                        visible: view.panel === 0
                        objectName: "listenPanel"
                        title: "WHAT WOULD YOU LIKE TO HEAR?"
                        Repeater {
                            model: scanner.activities
                            Tk.ListRow {
                                required property var modelData
                                text: modelData.title
                                secondaryText: modelData.note
                                iconName: modelData.icon
                                tooltip: modelData.note
                                onClicked: scanner.activity(modelData.id)
                            }
                        }
                        Tk.Divider {}
                        Hint { text: "Each choice tunes the radio, picks the mode and squelch, and starts any matching decoder. Aircraft tracking and device capture have their own tabs above." }
                        Field {
                            visible: radio.demod === "wfm"
                            label: "Stereo"
                            Tk.Switch { id: stereoSwitch; text: radio.stereoLocked ? "Pilot found" : "When broadcast"; tooltip: "Decode the stereo difference signal when the 19 kHz pilot is present"; onToggled: radio.stereo = checked
                                Binding { target: stereoSwitch; property: "checked"; value: radio.stereo } }
                        }
                        Field {
                            visible: radio.demod === "wfm"
                            label: "De-emphasis"
                            Tk.Segmented { id: deemph; stretch: true; Tk.Flex.flex: 1; model: [{text: "75 µs", tooltip: "Americas and South Korea"}, {text: "50 µs", tooltip: "Rest of the world"}, {text: "Off", tooltip: "No treble correction"}]
                                onActivated: (index) => radio.deemphasis = [75, 50, 0][index]
                                Binding { target: deemph; property: "currentIndex"; value: radio.deemphasis === 75 ? 0 : radio.deemphasis === 50 ? 1 : 2 } }
                        }
                        Field {
                            visible: radio.demod === "nfm" || radio.demod === "am"
                            label: "Voice filter"
                            Tk.Switch { id: voiceSwitch; text: "Speech band only"; tooltip: "Limit audio to the speech range and remove sub-audible tones. Turn off for data or music."; onToggled: radio.voiceFilter = checked
                                Binding { target: voiceSwitch; property: "checked"; value: radio.voiceFilter } }
                        }
                        Field {
                            visible: radio.demod === "cw"
                            label: "CW pitch"
                            Tk.Slider { id: pitch; Tk.Flex.flex: 1; from: 300; to: 1200; stepSize: 10; showValue: true; suffix: " Hz"; onValueModified: (v) => radio.cwPitch = v
                                Binding { target: pitch; property: "value"; value: radio.cwPitch } }
                        }
                    }

                    // Tuner: everything the RTL-SDR hardware itself can be told.
                    Group {
                        visible: view.panel === 1
                        objectName: "tunerPanel"
                        title: "RECEIVER HARDWARE" + (radio.tuner ? "  ·  " + radio.tuner : "")
                        Field {
                            label: "Capture centre"
                            Tk.Label { text: radio.frequency.toFixed(4) + " MHz"; font.family: Tk.Theme.font.monoFamily; Tk.Flex.flex: 1 }
                        }
                        Field {
                            label: "Sample rate"
                            Tk.ComboBox { id: rateBox; objectName: "sampleRateBox"; Tk.Flex.flex: 1; model: radio.sampleRates; textRole: "label"; valueRole: "value"
                                tooltip: "Also the width of spectrum you can see at once. Device capture always uses 2.048 MS/s."
                                onActivated: radio.sampleRate = currentValue
                                Binding { target: rateBox; property: "currentIndex"; value: radio.sampleRates.findIndex(entry => entry.value === radio.sampleRate) } }
                        }
                        Field {
                            label: "Tuner gain"
                            Tk.Slider {
                                id: gainSlider
                                objectName: "gainSlider"
                                Tk.Flex.flex: 1
                                enabled: !radio.autoGain
                                from: 0; to: Math.max(1, radio.gains.length - 1); stepSize: 1
                                tooltip: "Amplification ahead of the converter. Too much causes overload; too little buries weak signals."
                                onValueModified: (v) => radio.setGain(radio.gains[Math.round(v)])
                                Binding { target: gainSlider; property: "value"; value: { let best = 0; for (let i = 0; i < radio.gains.length; ++i) if (radio.gains[i] <= radio.gain + 0.01) best = i; return best } }
                            }
                            Tk.Label { text: radio.autoGain ? "auto" : radio.gain.toFixed(1) + " dB"; font.family: Tk.Theme.font.monoFamily; Tk.Flex.basis: 60; Tk.Flex.shrink: 0; horizontalAlignment: Text.AlignRight }
                        }
                        Field {
                            label: "Automatic gain"
                            Tk.Switch { id: autoGainSwitch; text: "Tuner AGC"; tooltip: "Let the tuner chip choose its own gain"; onToggled: radio.autoGain = checked
                                Binding { target: autoGainSwitch; property: "checked"; value: radio.autoGain } }
                        }
                        Field {
                            label: "Gain assist"
                            Tk.Switch { id: assistSwitch; text: "Lower gain on overload"; tooltip: "Steps manual gain down while the converter is clipping. It never raises gain."; onToggled: radio.gainAssist = checked
                                Binding { target: assistSwitch; property: "checked"; value: radio.gainAssist } }
                        }
                        Field {
                            label: "Digital AGC"
                            Tk.Switch { id: agcSwitch; text: "RTL2832 AGC"; tooltip: "The converter chip's own level control. Usually best left off."; onToggled: radio.rtlAgc = checked
                                Binding { target: agcSwitch; property: "checked"; value: radio.rtlAgc } }
                        }
                        Field {
                            label: "Correction"
                            Tk.NumberField { id: ppmField; objectName: "ppmField"; Tk.Flex.flex: 1; from: -200; to: 200; stepSize: 1; suffix: " ppm"
                                tooltip: "Crystal error correction. Tune a signal of known frequency and adjust until it sits on the dial."
                                onValueModified: (v) => radio.ppm = Math.round(v)
                                Binding { target: ppmField; property: "value"; value: radio.ppm } }
                        }
                        Field {
                            label: "Direct sampling"
                            Tk.ComboBox { id: directBox; Tk.Flex.flex: 1; model: [{text: "Off (use the tuner)", value: 0}, {text: "I input (HF, older sticks)", value: 1}, {text: "Q input (HF, older sticks)", value: 2}]
                                textRole: "text"; valueRole: "value"
                                tooltip: "Bypass the tuner to receive below 24 MHz on receivers without a built-in upconverter"
                                onActivated: radio.directSampling = currentValue
                                Binding { target: directBox; property: "currentIndex"; value: radio.directSampling } }
                        }
                        Field {
                            label: "Offset tuning"
                            Tk.Switch { id: offsetSwitch; text: "Zero-IF tuners only"; tooltip: "Moves the tuner off centre to avoid the DC spike of E4000-type tuners"; onToggled: radio.offsetTuning = checked
                                Binding { target: offsetSwitch; property: "checked"; value: radio.offsetTuning } }
                        }
                        Field {
                            label: "Antenna power"
                            Tk.Switch { id: biasSwitch; objectName: "biasSwitch"; text: "Bias tee 4.5 V"; tooltip: "Powers an active antenna or amplifier through the coax. Only switch on when one is connected."; onToggled: radio.biasTee = checked
                                Binding { target: biasSwitch; property: "checked"; value: radio.biasTee } }
                        }
                        Tk.Notice { visible: radio.biasTee; variant: "warning"; text: "Voltage is on the antenna connector. Do not connect a DC-shorted antenna. It switches off when the receiver stops." }
                        Hint { text: "Changes apply immediately while receiving. Tuning range 0.5–1766 MHz; reception below 24 MHz needs an RTL-SDR Blog V4 or direct sampling." }
                    }

                    // Display: how the spectrum is computed and drawn.
                    Group {
                        visible: view.panel === 2
                        objectName: "displayPanel"
                        title: "SPECTRUM ANALYSIS"
                        Field {
                            label: "Resolution"
                            Tk.ComboBox { id: fftBox; objectName: "fftBox"; Tk.Flex.flex: 1
                                model: [512, 1024, 2048, 4096, 8192, 16384].map(n => ({text: n + " bins · " + view.hz(radio.sampleRate / n), value: n}))
                                textRole: "text"; valueRole: "value"
                                tooltip: "More bins separate closer signals but each spectrum covers a longer time"
                                onActivated: radio.fftSize = currentValue
                                Binding { target: fftBox; property: "currentIndex"; value: [512, 1024, 2048, 4096, 8192, 16384].indexOf(radio.fftSize) } }
                        }
                        Field {
                            label: "Window"
                            Tk.ComboBox { id: windowBox; Tk.Flex.flex: 1; model: [{text: "Hann (general use)", value: 0}, {text: "Blackman-Harris (weak next to strong)", value: 1}, {text: "Rectangular (sharpest, leaky)", value: 2}]
                                textRole: "text"; valueRole: "value"; onActivated: radio.window = currentValue
                                Binding { target: windowBox; property: "currentIndex"; value: radio.window } }
                        }
                        Field {
                            label: "Updates"
                            Tk.Slider { id: fpsSlider; Tk.Flex.flex: 1; from: 5; to: 60; stepSize: 5; showValue: true; suffix: " /s"; tooltip: "Spectra per second. Every spectrum averages all samples since the last one."
                                onValueModified: (v) => radio.frameRate = Math.round(v)
                                Binding { target: fpsSlider; property: "value"; value: radio.frameRate } }
                        }
                        Field {
                            label: "Trace smoothing"
                            Tk.Slider { id: smoothSlider; Tk.Flex.flex: 1; from: 0; to: 0.95; showValue: true; decimals: 2; tooltip: "Averages the trace over time; the waterfall is not smoothed"
                                onValueModified: (v) => display.smoothing = v
                                Binding { target: smoothSlider; property: "value"; value: display.smoothing } }
                        }
                        Tk.Label { text: "LEVELS AND COLOUR"; muted: true; font.pixelSize: Tk.Theme.font.caption; font.letterSpacing: Tk.Theme.font.trackingWide }
                        Field {
                            label: "Scale"
                            Tk.Switch { id: autoSwitch; text: "Follow the noise floor"; tooltip: "Set the vertical scale and waterfall colours from the measured noise floor"; onToggled: display.autoRange = checked
                                Binding { target: autoSwitch; property: "checked"; value: display.autoRange } }
                        }
                        Field {
                            visible: !display.autoRange
                            label: "Top of scale"
                            Tk.Slider { id: refSlider; Tk.Flex.flex: 1; from: -80; to: 10; stepSize: 5; showValue: true; suffix: " dB"; onValueModified: (v) => display.referenceDb = v
                                Binding { target: refSlider; property: "value"; value: display.referenceDb } }
                        }
                        Field {
                            visible: !display.autoRange
                            label: "Range"
                            Tk.Slider { id: rangeSlider; Tk.Flex.flex: 1; from: 30; to: 140; stepSize: 5; showValue: true; suffix: " dB"; onValueModified: (v) => display.rangeDb = v
                                Binding { target: rangeSlider; property: "value"; value: display.rangeDb } }
                        }
                        Field {
                            visible: display.autoRange
                            label: "Contrast"
                            Tk.Slider { id: contrastSlider; Tk.Flex.flex: 1; from: 15; to: 90; stepSize: 5; showValue: true; suffix: " dB"; tooltip: "Signal range mapped onto the waterfall colours"
                                onValueModified: (v) => display.contrastDb = v
                                Binding { target: contrastSlider; property: "value"; value: display.contrastDb } }
                        }
                        Field {
                            label: "Colours"
                            Tk.ComboBox { id: paletteBox; objectName: "paletteBox"; Tk.Flex.flex: 1; model: plot.paletteNames; onActivated: display.palette = currentIndex
                                Binding { target: paletteBox; property: "currentIndex"; value: display.palette } }
                        }
                        Field {
                            label: "Waterfall speed"
                            Tk.Slider { id: speedSlider; Tk.Flex.flex: 1; from: 1; to: 60; stepSize: 1; showValue: true; suffix: " rows/s"; tooltip: "Slower keeps more history on screen; each row shows the strongest level since the previous row"
                                onValueModified: (v) => display.waterfallSpeed = Math.round(v)
                                Binding { target: speedSlider; property: "value"; value: display.waterfallSpeed } }
                        }
                        Field {
                            label: "Plot height"
                            Tk.Slider { id: splitSlider; Tk.Flex.flex: 1; from: 0.15; to: 0.8; tooltip: "Share of the view given to the trace instead of the waterfall"
                                onValueModified: (v) => display.split = v
                                Binding { target: splitSlider; property: "value"; value: display.split } }
                        }
                        Field {
                            label: "Band labels"
                            Tk.Switch { id: bandSwitch; text: "Show allocations"; tooltip: "Coloured strip naming what each part of the spectrum is normally used for (United States)"; onToggled: display.showBands = checked
                                Binding { target: bandSwitch; property: "checked"; value: display.showBands } }
                        }
                        Tk.Button { text: "Clear waterfall history"; onClicked: plot.clearHistory() }
                    }

                    // Signals: what stands above the noise, here and across a range.
                    Group {
                        visible: view.panel === 3
                        objectName: "signalsPanel"
                        title: "SIGNALS IN VIEW"
                        Tk.Flex {
                            gap: Tk.Theme.space.sm
                            Tk.Button { objectName: "findSignals"; text: "Find signals"; variant: "accent"; iconName: "search"; available: radio.running; tooltip: "List everything standing clear of the noise in the current view"; onClicked: view.foundSignals = radio.findSignals(10) }
                            Tk.Button { text: "Clear"; onClicked: { view.foundSignals = []; } }
                        }
                        Repeater {
                            model: view.foundSignals
                            Tk.ListRow {
                                required property var modelData
                                text: modelData.mhz.toFixed(4) + " MHz  ·  " + modelData.snrDb.toFixed(0) + " dB"
                                secondaryText: (modelData.bandwidthKhz >= 1 ? modelData.bandwidthKhz.toFixed(0) + " kHz wide" : (modelData.bandwidthKhz * 1000).toFixed(0) + " Hz wide") + (modelData.band ? "  ·  " + modelData.band : "")
                                tooltip: "Tune to " + modelData.mhz.toFixed(4) + " MHz"
                                onClicked: radio.clickTune(modelData.mhz)
                            }
                        }
                        Hint { visible: view.foundSignals.length === 0; text: "Lists energy that stands at least 10 dB above the noise. It shows where signals are, not what they are." }
                        Tk.Divider {}
                        Tk.Label { text: "SEARCH A RANGE"; muted: true; font.pixelSize: Tk.Theme.font.caption; font.letterSpacing: Tk.Theme.font.trackingWide }
                        Field {
                            label: "From / to MHz"
                            Tk.TextField { id: rangeLow; Tk.Flex.flex: 1; text: radio.band.low !== undefined ? radio.band.low.toFixed(3) : (radio.vfo - 2).toFixed(3); Accessible.name: "Range start in megahertz" }
                            Tk.TextField { id: rangeHigh; Tk.Flex.flex: 1; text: radio.band.high !== undefined ? radio.band.high.toFixed(3) : (radio.vfo + 2).toFixed(3); Accessible.name: "Range end in megahertz" }
                        }
                        Tk.Flex {
                            gap: Tk.Theme.space.sm
                            Tk.Button { text: scanner.task === "scan" ? "Stop scan" : "Scan"; tooltip: "Pause on each active signal, move on when it goes quiet"; onClicked: scanner.task === "scan" ? scanner.stop() : scanner.scan(Number(rangeLow.text), Number(rangeHigh.text)) }
                            Tk.Button { objectName: "surveyButton"; text: scanner.task === "survey" ? "Stop survey" : "Survey"; tooltip: "Sweep the whole range once and list every signal found"; onClicked: scanner.task === "survey" ? scanner.stop() : scanner.survey(Number(rangeLow.text), Number(rangeHigh.text)) }
                        }
                        Hint { text: scanner.status }
                        Repeater {
                            model: scanner.results
                            Tk.ListRow {
                                required property var modelData
                                text: modelData.mhz.toFixed(4) + " MHz  ·  " + modelData.snrDb.toFixed(0) + " dB"
                                secondaryText: modelData.bandwidthKhz.toFixed(1) + " kHz wide" + (modelData.band ? "  ·  " + modelData.band : "")
                                onClicked: radio.clickTune(modelData.mhz)
                            }
                        }
                    }

                    // Decoders: data carried inside the tuned signal.
                    Group {
                        visible: view.panel === 4
                        objectName: "decodersPanel"
                        title: "DATA DECODERS"
                        Field { label: "FM station data"; Tk.Switch { id: rdsSwitch; text: "RDS / RBDS"; tooltip: "Station name, text and programme type from broadcast FM"; onToggled: radio.decodeRds = checked
                            Binding { target: rdsSwitch; property: "checked"; value: radio.decodeRds } } }
                        Field { label: "Packet radio"; Tk.Switch { id: packetSwitch; text: "AX.25 / APRS 1200"; tooltip: "Amateur packet on narrow FM, such as APRS on 144.390 MHz"; onToggled: radio.decodePackets = checked
                            Binding { target: packetSwitch; property: "checked"; value: radio.decodePackets } } }
                        Field { label: "Weather alerts"; Tk.Switch { id: sameSwitch; text: "NOAA SAME"; tooltip: "Alert headers sent on NOAA Weather Radio before warnings and tests"; onToggled: radio.decodeSame = checked
                            Binding { target: sameSwitch; property: "checked"; value: radio.decodeSame } } }
                        Rectangle {
                            visible: radio.demod === "wfm"
                            color: Tk.Theme.color.panel; radius: Tk.Theme.radius.md
                            implicitHeight: rdsBox.implicitHeight + Tk.Theme.space.md * 2
                            Tk.Flex {
                                id: rdsBox
                                anchors.fill: parent; anchors.margins: Tk.Theme.space.md
                                direction: Tk.Flex.Column; gap: Tk.Theme.space.xs
                                Tk.Label { objectName: "rdsName"; text: radio.rds.name || (radio.rds.synced ? "Station data arriving…" : "No station data yet"); font.pixelSize: Tk.Theme.font.title; color: Tk.Theme.color.accent }
                                Tk.Label { visible: text.length > 0; text: radio.rds.text || ""; wrapMode: Text.WordWrap }
                                Hint { text: [radio.rds.callSign, radio.rds.programType, radio.rds.pi ? "PI " + radio.rds.pi : "", radio.rds.clock].filter(s => s).join("  ·  ") }
                                Hint { text: radio.rds.blocks ? radio.rds.blocks + " blocks checked, " + radio.rds.blockErrors + " rejected" : "Needs a clear broadcast FM signal for a few seconds." }
                            }
                        }
                        Tk.Flex {
                            align: Tk.Flex.Center
                            Tk.Label { text: "DECODED MESSAGES  ·  " + radio.decoded.length; muted: true; font.pixelSize: Tk.Theme.font.caption; font.letterSpacing: Tk.Theme.font.trackingWide; Tk.Flex.flex: 1 }
                            Tk.Button { text: "Clear"; small: true; variant: "ghost"; onClicked: radio.clearDecoded() }
                        }
                        Repeater {
                            model: radio.decoded
                            Tk.Flex {
                                required property var modelData
                                direction: Tk.Flex.Column; gap: Tk.Theme.space.xs
                                Hint { text: modelData.time + "  ·  " + modelData.frequency.toFixed(3) + " MHz  ·  " + (modelData.kind === "same" ? "weather alert" : "packet") }
                                Tk.Label { text: modelData.text; wrapMode: Text.WrapAnywhere; font.family: Tk.Theme.font.monoFamily; font.pixelSize: Tk.Theme.font.small; selectable: true }
                            }
                        }
                        Hint { visible: radio.decoded.length === 0; text: "Packets and alert headers appear here only when their checksum or format is valid. They are also appended to decoded-messages.jsonl in the app's data folder." }
                    }

                    // Memory: bookmarks and recordings.
                    Group {
                        visible: view.panel === 5
                        objectName: "memoryPanel"
                        title: "BOOKMARKS  ·  " + bookmarks.items.length
                        Tk.Flex {
                            gap: Tk.Theme.space.sm
                            Tk.TextField { id: bookmarkName; Tk.Flex.flex: 1; placeholderText: "Name for " + radio.vfo.toFixed(4); Accessible.name: "Bookmark name"
                                onAccepted: { bookmarks.add(text, radio.vfo, radio.demod, radio.bandwidth); text = "" } }
                            Tk.Button { text: "Save"; variant: "accent"; onClicked: { bookmarks.add(bookmarkName.text, radio.vfo, radio.demod, radio.bandwidth); bookmarkName.text = "" } }
                        }
                        Repeater {
                            model: bookmarks.items
                            Tk.ListRow {
                                required property var modelData
                                required property int index
                                text: modelData.name
                                secondaryText: modelData.mhz.toFixed(4) + " MHz  ·  " + String(modelData.mode).toUpperCase()
                                selected: Math.abs(modelData.mhz - radio.vfo) < 0.0005
                                tooltip: "Tune to " + modelData.name
                                onClicked: { radio.setVfo(modelData.mhz); if (modelData.mode && modelData.mode !== "off") { radio.demod = modelData.mode; radio.bandwidth = modelData.bandwidth } }
                                trailing: Tk.IconButton { iconName: "trash-2"; small: true; tooltip: "Remove this bookmark"; onClicked: bookmarks.remove(index) }
                            }
                        }
                        Tk.Button { visible: bookmarks.items.length < 6; text: "Add common US channels"; tooltip: "Weather radio, calling frequencies, aviation and marine emergency, ISS and more"; onClicked: bookmarks.addCommonChannels() }
                        Tk.Divider {}
                        Tk.Label { text: "RECORD"; muted: true; font.pixelSize: Tk.Theme.font.caption; font.letterSpacing: Tk.Theme.font.trackingWide }
                        Tk.Flex {
                            gap: Tk.Theme.space.sm
                            Tk.Button {
                                objectName: "recordAudio"
                                text: radio.recording.audioActive ? "Stop audio" : "Record audio"
                                iconName: radio.recording.audioActive ? "square" : "circle"
                                variant: radio.recording.audioActive ? "danger" : "default"
                                available: radio.running && view.listening
                                tooltip: "Save what you hear as a 48 kHz WAV file"
                                onClicked: radio.recording.audioActive ? radio.stopAudioRecording() : radio.startAudioRecording()
                            }
                            Tk.Button {
                                objectName: "recordIq"
                                text: radio.recording.iqActive ? "Stop I/Q" : "Record I/Q"
                                iconName: radio.recording.iqActive ? "square" : "circle"
                                variant: radio.recording.iqActive ? "danger" : "default"
                                available: radio.running
                                tooltip: "Save the whole captured span as raw I/Q with SigMF metadata (" + (radio.sampleRate * 2 * 60 / 1048576).toFixed(0) + " MiB per minute)"
                                onClicked: radio.recording.iqActive ? radio.stopIqRecording() : radio.startIqRecording(iqLength.currentValue)
                            }
                        }
                        Field {
                            label: "I/Q length"
                            Tk.ComboBox { id: iqLength; Tk.Flex.flex: 1; model: [{text: "10 seconds", value: 10}, {text: "1 minute", value: 60}, {text: "5 minutes", value: 300}, {text: "Until stopped", value: 0}]; textRole: "text"; valueRole: "value"; currentIndex: 1 }
                        }
                        Hint {
                            objectName: "recordingStatus"
                            text: (radio.recording.note || "Nothing recorded this session.")
                                + (radio.recording.iqActive ? "  ·  " + (radio.recording.iqBytes / 1048576).toFixed(1) + " MiB" : "")
                                + (radio.recording.audioActive ? "  ·  " + radio.recording.audioSeconds.toFixed(0) + " s" : "")
                        }
                        Tk.Button { text: "Open recordings folder"; iconName: "folder-open"; onClicked: radio.openRecordings() }
                        Hint { text: "Recordings stay on this computer under the app's data folder, up to 4 GiB in total. Nothing is deleted automatically." }
                    }
                }
            }
        }
    }
}
