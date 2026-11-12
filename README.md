# QindaSDR

A native QindaTK signal observatory for an RTL-SDR receiver. Aircraft mode
decodes locally received ADS-B / Mode S messages on 1090 MHz; spectrum mode
shows a tunable 2.048 MHz slice and a scrolling waterfall. There are no online
aircraft feeds, synthetic targets, network listeners or background services.

Launch **QindaSDR** from the application menu or run `qindasdr`.
Only one mode can own the USB radio at a time. Switching modes releases the
previous receiver process. Closing the window stops its child receiver.
The last mode, frequency and gain are saved in per-user QSettings.
Bluetooth drone-ID scanning runs independently while the application is open.

## Controls

- **Aircraft**: select a callsign or plot marker for details. Scroll over the
  plot to zoom. Coordinates are decoded from broadcasts; detected aircraft
  without a complete, fresh position remain in the list. The plot centers on
  saved receiver location; use Location to set it and Fit aircraft to frame
  current traffic. Tracks retain up to
  180 received positions. Aircraft and coordinates expire after 60 seconds.
- **Spectrum**: enter a frequency in MHz, choose a preset, or click the plot
  to recenter. The supported UI tuning range is 24–1766 MHz. Gain buttons
  select common R820T/R828D tuner gains. Lower gain can help strong signals.
- **Space** starts/stops; **Ctrl+1/2** switches modes. Receiver details exposes
  the actual decoder/driver messages, including USB contention and failures.
- **Drone IDs / lookup** (**Ctrl+3**): searches saved Remote ID identifiers,
  shows encounter history, copies an ID, exports the complete identifier log
  to CSV in Documents, and opens the FAA public compliance search.
- **Device capture** (**Ctrl+4**): choose 433.92 or 915 MHz, then start automatic
  burst capture. The spectrum view uses the same I/Q stream and can remain
  visible while recording. Switching to aircraft mode or retuning stops capture.
- **ESP32 SDR** (**Ctrl+5**): independently view the ESP32-S3's raw radio
  spectrum and waterfall around 2.4 GHz, tune Wi-Fi/Bluetooth-band presets,
  and save checksum-verified raw I/Q snapshots.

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

## 433.92 / 915 MHz device capture

The RTL-SDR supplies 2.048 MS/s unsigned 8-bit interleaved I/Q. The selected
center covers ±1.024 MHz, not the entire ISM band. One receiver can listen to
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
serial protocol. **Use native USB** for the S3 spectrum view. It displays
40 MS/s on-chip 1,024-bin spectra and measured FFT coverage: continuous RF
capture does not mean every sample receives an FFT or reaches the host.
Every spectrum/statistics frame is CRC checked; damaged frames are excluded,
sequence gaps are counted, and stopped views are marked as retained data.
Display updates are coalesced to ten per second. Gain is automatic and
uncalibrated, so relative dBFS is not received dBm. Off-band tuning from
1850–2700 MHz is experimental; accepting a tuning command does not establish
PLL lock or useful antenna response.

**Save raw I/Q snapshot** pauses spectra, captures 16,380 samples (about
0.41 ms at 40 MS/s), verifies CRC32, saves and resumes. The `.esp-iq8` file
preserves the upstream signed 8-bit **I,-Q** pairs exactly; negate Q to
interpret standard complex I/Q. Its JSON sidecar records frequency, sample
rate, host UTC, firmware revision and checksum. Files are private and retained
under `~/.local/share/Qinda/QindaSDR/esp-captures/`, with a 64 MiB budget that
never silently deletes recordings. These snapshots have gaps and are not a
continuous packet recording. The RTL-SDR remains independent; the two radios
do not have synchronized sampling clocks.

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

The waterfall uses an averaged 2,048-point Hann FFT with a DC-removal notch,
1 kHz bin spacing and a nominal 80 ms update interval. Power is dBFS per
coherent FFT bin, not calibrated antenna power or dBm. History is about 38
seconds while samples arrive. Waterfall contrast adapts to the smoothed
20th-percentile noise floor over a 35 dB range. Peak detection
excludes the DC notch and outer edges. No audio is played.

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

Dependencies: Qt 6 Quick/QML, DBus, SerialPort and SQLite support, QindaTK,
BlueZ, `rtl-sdr`, FlightAware `dump1090`, and `rtl_433` 25.12 or newer.
The snapshot ebuild builds immutable source from a locally published archive.
It installs the executable, application entry and icon. It enables no service.

Development builds (not installations):

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
# Use the actual configured limits from `portageq envvar MAKEOPTS`.
# On qinda at creation: ninja -C build -j24 -l24
ctest --test-dir build --output-on-failure
```

`--sky` opens aircraft mode. `--check` verifies the QML scene without opening hardware; add `--spectrum
101.1` to check the other mode. `--grab path.png`, `--report path.json`,
`--capture-delay 10`, `--size 1000x680`, and `--quit-after 15` support bounded
visual/hardware verification. Ordinary launch leaves the app running.
`--drones` opens the drone log. `--check --drones --check-fixture` uses explicitly
labeled, in-memory test IDs; it does not scan or touch the real persistent log.

The core test exercises signed complex tones, dBFS normalization, DC removal,
incomplete sample blocks, missing telemetry, coordinate validation and expiry.
Drone tests cover protocol framing, invalid input, message packs, typed IDs,
database restart persistence, lookup, encounters and CSV escaping. An isolated
fake BlueZ service tests actual D-Bus serialization, live advertisement routing,
cached-data exclusion, discovery-session ownership and rapid start/stop.

License: LGPL-3.0-or-later. The independently installed receiver tools retain
their own licenses.
