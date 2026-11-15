# QindaSDR

A native QindaTK radio receiver and signal observatory for an RTL-SDR, with an
optional ESP32-S3 as a second receiver for 1.85–2.75 GHz. It tunes, listens,
decodes and records; it never transmits. Everything shown comes from the
connected receivers: there are no online feeds, synthetic targets, network
listeners or background services.

Launch **QindaSDR** from the application menu or run `qindasdr`.

| Tab | What it does |
|---|---|
| **01 Aircraft** | ADS-B / Mode S on 1090 MHz on a map (dump1090) |
| **02 Radio / spectrum** | Tune 0.5–1766 MHz, listen in FM/NFM/AM/SSB/CW, decode, scan, record |
| **03 Drone IDs** | Persistent Bluetooth / Wi-Fi Remote ID log and lookup |
| **04 Device capture** | 315 / 345 / 433.92 / 915 MHz burst capture and rtl_433 decoding |
| **05 ESP32 SDR** | 2.4 GHz wide spectrum or a gap-free narrow I/Q stream from an ESP32-S3 |

One mode owns the RTL-SDR at a time (aircraft, radio or device capture); the
ESP32 and the Bluetooth drone-ID scanner run independently of it. Closing the
window stops every receiver process the application started. Settings are
per-user QSettings.

## Radio: tuning and listening

The radio tab shows about 2 MHz of spectrum (0.25–3.2 MHz, selectable) with a
waterfall, and demodulates one channel inside it.

**The easy way.** The **Listen** panel has one-step setups: FM radio, weather
radio, air traffic, amateur 2 m, APRS packets, FRS/GMRS, marine VHF, railroad
and AM broadcast. Each tunes the radio, picks the mode, filter width and
squelch, and starts any matching decoder. **Seek** jumps to the next signal in
the band, like a car radio. **Ask the assistant** (below) does the same from a
sentence.

**By hand.**

- Type a frequency (`101.1`, `162.55 MHz`, `7200k`) and press Enter, click a
  signal on the plot, use the arrows, the mouse wheel or the arrow keys to step,
  or drag the plot to move the view. Ctrl + wheel (or `+` / `-`) zooms; `Home`
  shows the whole span again.
- The capture centre and the tuned channel are separate: tuning inside the view
  is instant and does not touch the hardware. The receiver retunes, changes
  gain and changes sample rate *live*; nothing restarts.
- **Modes:** broadcast FM (stereo when a 19 kHz pilot is present, 75/50 µs
  de-emphasis), narrow FM, AM, upper and lower sideband, and CW with an
  adjustable pitch. The shaded band on the plot is the channel filter; drag its
  edges or use the slider.
- **Pick mode from band** applies the usual mode, width and tuning step when you
  cross into a different allocation (United States band plan, shown as the
  coloured strip above the trace). It suggests; it never claims a signal is
  present.
- **Squelch:** open, automatic (a set number of dB above the measured noise) or
  a fixed level. The signal bar shows the channel level with the noise level
  marked.
- Space starts/stops, Ctrl+1…5 switch tabs, Ctrl+K opens the assistant.

Levels are **dBFS relative to the converter's full scale**, not calibrated
power or dBm. Gain and antenna change what you see.

### Receiver hardware (Tuner panel)

Sample rate, tuner gain (every step the tuner reports, or the tuner's own
AGC), the RTL2832 digital AGC, crystal correction in ppm, direct sampling for
HF on receivers without an upconverter, offset tuning for zero-IF tuners, and
the bias tee. Rates above 2.4 MS/s may drop samples on some USB controllers;
lost blocks are counted and shown, never hidden.

**Gain assist** (on by default) steps manual gain *down* while the converter is
clipping and restores your own setting when you tune elsewhere. It never raises
gain. An **OVERLOAD** badge shows the share of samples at the converter's rails.

The **bias tee** puts 4.5 V on the antenna connector to power an active
antenna. It is never restored from settings, is switched off again when the
receiver stops, and is not available to the assistant.

Tuning range is 0.5–1766 MHz. Reception below 24 MHz needs an RTL-SDR Blog V4
(built-in upconverter) or direct sampling; accepting a frequency does not mean
the hardware receives well there.

### Display

FFT size 512–16,384 bins, Hann / Blackman-Harris / rectangular window, 5–60
spectra per second, trace smoothing, peak hold, automatic or manual scale,
five colour maps and waterfall speed. Every spectrum averages all samples since
the previous one, and each waterfall row shows the strongest level since the
previous row; nothing is interpolated in time. When the receiver is retuned the
history slides with the frequency axis and the part no longer in view is
blanked.

### Signals, scanning and bookmarks

- **Find signals** lists energy standing at least 10 dB above the noise in the
  current view, with centre, width and strength. It locates signals; it does not
  identify them.
- **Scan** steps through a range and pauses wherever something is transmitting,
  moving on after 2.5 s of quiet. **Survey** sweeps a range once (up to 250 MHz)
  and lists everything found, then returns to where you were. Both use the
  spectrum to check hundreds of channels per hop instead of stepping one channel
  at a time.
- **Bookmarks** are stored in `bookmarks.json` in the data folder and shown as
  flags on the plot. *Add common US channels* adds NOAA weather, calling
  frequencies, aviation and marine emergency, ISS, MURS and a few more.

### Decoders

| Decoder | Signal | Notes |
|---|---|---|
| RDS / RBDS | Broadcast FM | Station name, radio text, programme type, clock, and four-letter K/W call signs derived from the PI code. Blocks are accepted only with an exact checkword; a station identity must repeat before it is shown. |
| AX.25 / APRS | 1200 baud packet on narrow FM | Frames are shown only if the frame check sequence is valid. |
| NOAA SAME | Weather radio alert headers | Event, areas (FIPS codes), issue time, duration and station. The three repeats are reported once. |
| ADS-B / Mode S | 1090 MHz | Aircraft tab (dump1090, CRC checked, no bit correction). |
| rtl_433 devices | 315 / 345 / 433.92 / 915 MHz | Device capture tab. |
| Remote ID | Bluetooth, Wi-Fi | Drone ID tab. |

Decoded packets and alert headers are listed in the **Decode** panel and
appended to `decoded-messages.jsonl` in the data folder.

### Recording

- **Audio:** what you hear, as a 48 kHz stereo WAV (two-hour limit per file).
- **I/Q:** the whole captured span as raw unsigned 8-bit I/Q in
  [SigMF](https://sigmf.org) form (`.sigmf-data` + `.sigmf-meta`), for 10 s,
  1 min, 5 min or until stopped. A retune during a recording is written as a
  new SigMF capture segment.

Recordings are owner-only files under
`~/.local/share/Qinda/QindaSDR/recordings/`, capped at 4 GiB in total. Nothing
is deleted automatically; move files out to free space.

## Assistant

**Ask the assistant** (or Ctrl+K) opens a panel where you can ask or instruct in
plain words: *“play the local weather radio”*, *“what am I hearing?”*, *“find
something active on 2 metres”*, *“why is this noisy?”*. It works the receivers
through the same controls you have and explains what it did.

It uses the Claude API from Anthropic, so it needs an API key and an internet
connection. Paste the key in the assistant's settings; it is saved to
`~/.config/Qinda/QindaSDR/anthropic-api-key`, readable only by you, and sent
only to `api.anthropic.com`. An `ANTHROPIC_API_KEY` environment variable takes
precedence if set.

- **What is sent:** only when you send a message — your words, the radio's
  settings and measurements, decoded text and, if *Let it see the spectrum
  display* is on, a picture of the spectrum and waterfall. Nothing is sent at
  any other time, and receiver location is never included.
- **What it can do:** tune, choose modes and filters, set gain and sample rate,
  seek, scan, survey, read decoder output, bookmark, record, switch tabs, start
  device capture and control the ESP32 receiver.
- **What it cannot do:** transmit (nothing here can), flash firmware, switch
  the bias tee, drive GPIO pins, delete files or remove bookmarks.
- **Honesty:** it is told to report only what the app's measurements and
  decoders returned, and to say when an identification is an inference. Treat
  its identification of an unknown signal as an informed guess.
- **Cost:** each request is billed to your Anthropic account. The panel shows an
  estimate for the session and a running total computed from token counts; the
  Anthropic console has the exact figure. The model is selectable (Claude
  Opus 5.5 by default; Sonnet 5.5 and Haiku 5.5 cost less, Fable 5.2 more).

The rest of the application works without it.

## Controls in the other tabs

- **Aircraft**: select a callsign or plot marker for details. Scroll over the
  plot to zoom. Coordinates are decoded from broadcasts; detected aircraft
  without a complete, fresh position remain in the list. The plot centers on
  saved receiver location; use Location to set it and Fit aircraft to frame
  current traffic. Tracks retain up to
  180 received positions. Aircraft and coordinates expire after 60 seconds.
- **Drone IDs / lookup** (**Ctrl+3**): searches saved Remote ID identifiers,
  shows encounter history, copies an ID, exports the complete identifier log
  to CSV in Documents, and opens the FAA public compliance search.
- **Device capture** (**Ctrl+4**): choose 315, 345, 433.92 or 915 MHz (or type
  another centre), then start automatic burst capture. Switching to aircraft
  mode or moving the radio's capture centre stops capture.
- **ESP32 SDR** (**Ctrl+5**): see below.

## Aircraft map and altitude

The aircraft view uses QindaTK's geographic canvas for Web Mercator panning,
zooming and coordinates. An application-level tile loader requests only the
visible OpenStreetMap tiles, identifies itself as QindaSDR, honors HTTP caching,
limits concurrency to four requests and keeps a bounded 128 MiB disk cache.
The map shows attribution with a link to its license. No area-prefetch or tile
archive feature is provided. The **Map online** button pauses downloads while
leaving previously cached tiles and received aircraft available.

Receiver latitude, longitude, label and map camera are per-user settings,
not embedded in the source. The map provider sees the visible tile area, not
the label or a street address. **Receiver** recenters the map; **Fit aircraft**
fits traffic and receiver. Dashed rings mark 10, 25 and 50 nautical miles.
Distances and true bearings use spherical geodesics. Before a receiver location
is set, the map can center on received aircraft, but it shows no receiver
marker or receiver-relative distance. All receiver coordinates are editable.

Aircraft altitude comes from dump1090's `alt_baro`: **barometric feet using the
standard pressure reference, not height above ground**. In elevated places
such as Arvada, a 5,000-something-foot reading can be near terrain elevation.
Weather pressure differences also matter; the app does not invent an AGL value.
An explicit surface state is shown as **On ground**, not “ground ft”.

## Device capture (315 / 345 / 433.92 / 915 MHz)

Device capture always runs the RTL-SDR at 2.048 MS/s (it sets that rate when it
starts). The selected center covers ±1.024 MHz, not an entire band; any centre
from 1.6 to 1764.9 MHz can be typed. One receiver can listen to
one band at a time. Aircraft reception pauses during device capture; Bluetooth
drone ID logging continues independently.

One application-owned `rtl_433` process reads that I/Q stream through stdin
with all normal validity-checked decoders, pulse analysis and `-S all` raw
capture enabled. It does not open USB or use user configurations/network outputs.
OOK/FSK burst candidates are saved even if their protocol is unrecognized.
A second detector saves unclassified wideband energy rises above 6 dB after
noise calibration, including pretrigger samples and a 60 ms tail. Its events
are capped at two seconds and can include interference or analog signals.
It does not claim to recognize every digital modulation. **Record 2 seconds**
captures arbitrary I/Q regardless of automatic detection.

Files are retained under `~/.local/share/Qinda/QindaSDR/captures/`, in a unique
timestamped directory for each band/session. Raw `.cu8` files retain center
frequency, sample rate, time and detector metadata in JSON sidecars; the
session metadata includes gain and coverage. `decoded.jsonl` retains recognized
decoder messages, actual receipt UTC and capture frequency. Candidate bursts
are not labeled verified packets, and 433/915 MHz activity is not by itself
evidence of a drone. Separate detectors can save overlapping observations.

The app stops near a 512 MiB total capture budget and never silently deletes
recordings. Move files out of the folder to resume when full. A decoder that
cannot keep up causes an explicit stop rather than silent input sample drops.
The UI shows the latest 200 raw files and decoded messages from this app run;
all files and JSON logs remain on disk. `--capture-433` or `--capture-915` starts
the selected capture immediately; `--packets` only opens its view.

## Drone Remote ID log

The RTL-SDR does not receive the Bluetooth/Wi-Fi bands used by standard drone
Remote ID. This feature uses the computer's existing **Bluetooth adapter and
BlueZ** alongside the SDR. Scanning starts automatically on a powered adapter;
the independent **Stop ID scanning** control persists across restarts. It
does not pair, connect to drones, power on a disabled adapter, or change Wi-Fi
configuration. Closing the application releases its own discovery session.
Other Bluetooth applications' sessions are preserved.

Only live `0xFFFA` service advertisements with OpenDroneID application code
`0x0D` and valid Basic ID messages are logged. Versions 1 and 2, single messages
and message packs are supported. Cached BlueZ service data and RSSI-only
updates cannot create sightings. Serial numbers, broadcast CAA registration
IDs, UTM UUIDs and binary session IDs retain distinct types. A broadcast ID is
a transmitter's claim, not proof of a registration or a unique physical drone.

**Coverage:** Bluetooth advertisements delivered by the adapter/BlueZ stack,
plus Wi-Fi Beacon/NAN and Bluetooth reports from an optional ESP32 receiver.
Bluetooth long-range/extended reception depends on the adapter and firmware.
Proprietary drone control/video protocols are not decoded. An empty log does
not establish that no drones are nearby.

### ESP32-S3 USB receiver

Two different firmwares are supported. **ESP-SDR** uses the newly exposed
raw I/Q path in the ESP32 radio and supplies the fifth tab. The original
**QindaSDR receiver** firmware decodes Wi-Fi/BLE Remote ID. One firmware is
active on the board at a time. The computer's Bluetooth adapter continues
Remote ID logging independently when the ESP32 is running SDR firmware.

The official `dev-embedded/esp-sdr-firmware` Portage package preserves the
upstream ESP32-S3 workflow images, manifest hashes and source/SDK provenance.
It installs under `/usr/share/qindasdr/firmware/esp-sdr/`; installation never
flashes hardware. The earlier Remote ID images remain separately installed
under `/usr/share/qindasdr/firmware/esp32s3/` for restoration. The verified full
original flash backup must be retained when changing between firmwares.

ESP-SDR is automatically identified on connection through its versioned
serial protocol, and the app asks the board what it supports (`CAPS`,
`LIMITS?`, `RANGE?`, `GPIO?`, `SPECINFO?`) instead of assuming. **Use native
USB.** Every binary frame is CRC checked; damaged frames are excluded, gaps
are counted, and stopped views are marked as retained data. The tab offers two
views of the one radio:

- **Wide spectrum** — the chip's own FFT at 16, 40 or 80 MS/s (80 shows the
  whole 2.4 GHz band at once) with 256–2,048 bins and an average or maximum
  detector. The radio keeps capturing between FFTs but only part of the signal
  is analyzed; the measured share is shown as *FFT coverage*. Wi-Fi channels
  1/6/11 and the Bluetooth LE advertising channels are marked, and *Wi-Fi
  channel activity* shows the share of recent frames with energy well above the
  floor. Because coverage is partial, short bursts can be missed: it shows
  activity, not device identity.
- **Narrow I/Q stream** — gap-free complex samples at 15.6–250 kS/s, filtered
  and decimated on the board's second core. The host computes a fine-resolution
  spectrum and can demodulate (NFM, AM, SSB, FM) and record it. By default the
  local oscillator is parked 4 MHz below the wanted centre so its leakage stays
  out of view. Most 2.4 GHz traffic is wideband digital and cannot be heard;
  this is for narrowband signals.

**Front end:** automatic (the chip's Wi-Fi AGC, which clips on strong continuous
signals) or manual gain as a gain-table index — not decibels; the analog filter
width (13–69 MHz on the S3); the DC tracker; and tuning in 1 kHz steps (whole
megahertz plus the firmware's fine offset). Reception was measured upstream on
the ESP32-S3 from about 1850 to 2750 MHz; outside 2400–2483.5 MHz it is
experimental, the antenna is not matched, and accepting a tuning command does
not establish PLL lock. Gain is uncalibrated, so relative dBFS is not received
dBm. **Spare output pins** the firmware offers can be floated or driven low or
high for an antenna switch or amplifier; numbers are chip GPIO numbers and the
pins float again when the board restarts. Changing a setting briefly stops and
restarts the capture.

**Save raw I/Q snapshot** captures one burst of up to 16,380 samples at 16, 40
or 80 MS/s, in 8-bit or the converter's full 10-bit precision, verifies CRC32,
saves and resumes. `.esp-iq8` preserves the upstream signed 8-bit **I,-Q** pairs
exactly and `.esp-iq10` the packed 20-bit pairs; negate Q to interpret standard
complex I/Q. The JSON sidecar records frequency, sample rate, gain setting,
host UTC, firmware revision and checksum. Snapshots are private files under
`~/.local/share/Qinda/QindaSDR/esp-captures/` with a 64 MiB budget. A snapshot
is one burst, not a continuous recording. **Record I/Q** in the narrow stream
view writes standard signed 8-bit I/Q with SigMF metadata to
`esp-recordings/`. Nothing is deleted automatically. The RTL-SDR remains
independent; the two radios do not have synchronized sampling clocks.

Verified on an ESP32-S3 with firmware `a8eaac1`: discovery, spectra at all
three rates, fine tuning, manual gain, analog bandwidth, 8- and 10-bit
snapshots, and the 250 kS/s stream with recording. GPIO switching was exercised
only against the simulated firmware used by ctest.

Protocol source: [ESPARGOS ESP-SDR](https://github.com/ESPARGOS/esp-sdr),
revision `a8eaac1758d7567be9d6e82698f36f025573cb62`.

The **Drone IDs** tab lists USB serial ports. Select the flashed board and
click **Connect ESP32**. The app opens it at 115200 baud and saves its physical
USB serial identity for reconnects. It never probes arbitrary serial devices.
The native USB port works with the QindaSDR receiver firmware; no external
UART wiring is necessary. This receiver runs alongside the RTL-SDR regardless
of which SDR band is selected. Each logged ID retains its reception source.

The optional Portage package `dev-embedded/qindasdr-esp32-firmware` contains a
passive receiver for the verified ESP32-S3/16 MB board. See
[firmware details](firmware/README.md) for hardware, coverage, backup and flash
information. Installation never flashes automatically. The firmware replaces
the board's previous application; it is not a general-purpose SDR.

The serial reader accepts bounded newline-delimited QindaSDR/Orecchino-style
live `rid` JSON, as well as legacy interface-number reports. Heartbeats mark
the receiver active but never create drone sightings. Old device log replies,
malformed lines and oversized input are rejected. Serial reports do not invent
raw radio bytes that the firmware did not supply.

The SQLite log lives in
`~/.local/share/Qinda/QindaSDR/drone-ids.sqlite3` (or the configured XDG data
directory), with owner-only file permissions. It retains identifier type,
aircraft type, first/last UTC reception, observation count, last RSSI,
transmitter address, reception source and raw Basic ID bytes when available.
A gap over 60 seconds begins a new
encounter. Search covers all saved IDs; the UI shows the newest 500 matches
and the selected ID's newest 100 encounters. CSV exports all identifier
summaries and escapes spreadsheet formulas. The database retains full history.

The lookup searches **local reception history**. The FAA public Declaration
of Compliance list helps check makes/models, not owners or registration
status. FAA serial-to-registration queries through DiSCVR are restricted to
authorized agencies. No identifiers or log files are uploaded automatically.

Protocol and API references:

- [OpenDroneID wire definitions](https://github.com/opendroneid/opendroneid-core-c/blob/849c03adbe0cdd68997a462fafab397edcfe53f3/libopendroneid/opendroneid.h)
- [Bluetooth service framing](https://github.com/opendroneid/receiver-android/blob/4cfaaef82d3794a582ac3f7ab4e4f7d95551699b/Android/app/src/main/java/org/opendroneid/android/bluetooth/BluetoothScanner.java)
- [BlueZ Adapter API](https://github.com/bluez/bluez/blob/master/doc/org.bluez.Adapter.rst)
- [FAA public compliance list](https://uasdoc.faa.gov/listDocs)
- [FAA registration lookup access](https://www.faa.gov/uas/public_safety_gov/discvr_tool)

Spectrum power is dBFS per coherent FFT bin (a full-scale tone reads 0 dB with
any window or FFT size), not calibrated antenna power or dBm. With automatic
scaling the waterfall colours follow the smoothed 20th-percentile noise floor.
Peak detection excludes the DC notch and outer edges.

ADS-B requires suitable reception at 1090 MHz and repeated position messages.
Weak reception may show altitude/speed without a position. A clear view near
a window helps. `dump1090` performs CRC checks; this app disables bit correction.
The plot is an approximate local geographic projection with a nautical-mile
scale, not a navigation instrument. OpenStreetMap supplies the basemap; terrain
elevation and weather pressure are not used to calculate ground clearance.

## Build and installation

Canonical source: `qinda:~/git/QindaSDR.git`; main checkout:
`qinda:~/work_SPaC3/QindaSDR`. The ebuild is in `packaging/gentoo/` and
QindaGentoo as `net-wireless/qindasdr`. Install only through Portage.

Dependencies: Qt 6 Quick/QML, Multimedia, Network (with TLS), DBus, SerialPort
and SQLite support, QindaTK, BlueZ, `rtl-sdr` (library and headers), FlightAware
`dump1090`, and `rtl_433` 25.12 or newer.
The snapshot ebuild builds immutable source from a locally published archive.
It installs `qindasdr`, the `qindasdr-rtl` receiver helper, the application
entry and icon. It enables no service.

### How the pieces fit

- `qindasdr-rtl` is a small helper that owns the RTL-SDR through librtlsdr. The
  application starts it, sends tuner commands on its stdin and reads framed raw
  I/Q from its stdout; every block carries the centre frequency, sample rate
  and gain it was captured with, plus a sequence number and a dropped-block
  count. It exits when its stdin closes, so the radio is released if the
  application dies, and it opens no network socket. Aircraft mode still runs
  `dump1090`, which opens the device itself.
- A DSP thread per receiver computes spectra, demodulates one channel to
  48 kHz audio, runs the decoders and writes recordings. If it falls more than
  a second behind, blocks are dropped and counted rather than queued.
- Audio goes to the default output through Qt Multimedia, and the device is
  held only while a channel is being demodulated.

Development builds (not installations):

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
# Use the actual configured limits from `portageq envvar MAKEOPTS`.
# On qinda at creation: ninja -C build -j24 -l24
ctest --test-dir build --output-on-failure
```

For a development run, put the build directory first on `PATH` (or set
`QINDASDR_RTL_HELPER`) so the freshly built helper is used.

`--sky` opens aircraft mode. `--check` verifies the QML scene without opening hardware; add `--spectrum
101.1` to check the other mode. `--grab path.png`, `--report path.json`,
`--capture-delay 10`, `--size 1000x680`, and `--quit-after 15` support bounded
visual/hardware verification. Ordinary launch leaves the app running.
`--drones` opens the drone log. `--check --drones --check-fixture` uses explicitly
labeled, in-memory test IDs; it does not scan or touch the real persistent log.
`--check` also never reads or stores the assistant's API key, opens no sound
device and writes no recordings or bookmarks.

For hardware verification: `--demod wfm`, `--activity weather`, `--panel
decoders`, `--assistant`, `--mute` (keeps the speakers silent while everything
else runs), `--record-audio N`, `--record-iq N`, and the scripted
`--set object.property=value@seconds` / `--call object.method(number)@seconds`
on `radio`, `espSdr` and `scanner`. `--ask "…"` sends one request to the
assistant and therefore uses the network and the API key.
`QINDASDR_ESP_TRACE=1` prints the ESP-SDR command exchange.

The core test exercises signed complex tones, dBFS normalization, DC removal,
incomplete sample blocks, missing telemetry, coordinate validation and expiry.
The DSP test modulates synthetic, clearly artificial signals and checks the
whole receive chain: FM mono and stereo, narrow FM, AM, both sidebands and CW,
a complete RDS broadcast, an APRS packet through the FM receiver, a SAME alert
header, the resampler, filter design and the signal finder. The receiver test
drives live retuning, gain, squelch, recording, seeking, surveying and presets
against a fixture that speaks the helper's framed protocol and emits synthetic
carriers; the ESP session test does the same against a simulated firmware
written from the published protocol; the assistant test runs the tool loop and
its error handling against a local stand-in for the API. None of them opens a
radio or the network. `tests/fake_rtl.cpp` is that fixture and is never
installed.
Drone tests cover protocol framing, invalid input, message packs, typed IDs,
database restart persistence, lookup, encounters and CSV escaping. An isolated
fake BlueZ service tests actual D-Bus serialization, live advertisement routing,
cached-data exclusion, discovery-session ownership and rapid start/stop.

License: LGPL-3.0-or-later. The independently installed receiver tools retain
their own licenses.
