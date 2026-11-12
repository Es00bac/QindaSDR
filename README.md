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
  received aircraft, not on an assumed receiver location. Tracks retain up to
  180 received positions. Aircraft and coordinates expire after 60 seconds.
- **Spectrum**: enter a frequency in MHz, choose a preset, or click the plot
  to recenter. The supported UI tuning range is 24–1766 MHz. Gain buttons
  select common R820T/R828D tuner gains. Lower gain can help strong signals.
- **Space** starts/stops; **Ctrl+1/2** switches modes. Receiver details exposes
  the actual decoder/driver messages, including USB contention and failures.
- **Drone IDs / lookup** (**Ctrl+3**): searches saved Remote ID identifiers,
  shows encounter history, copies an ID, exports the complete identifier log
  to CSV in Documents, and opens the FAA public compliance search.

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

**Coverage:** Bluetooth advertisements delivered by the adapter/BlueZ stack.
Wi-Fi Beacon/NAN Remote ID and proprietary drone protocols are not monitored.
Bluetooth long-range/extended reception depends on the adapter and stack.
An empty log does not establish that no drones are nearby.

The SQLite log lives in
`~/.local/share/Qinda/QindaSDR/drone-ids.sqlite3` (or the configured XDG data
directory), with owner-only file permissions. It retains identifier type,
aircraft type, first/last UTC reception, observation count, last RSSI,
transmitter address and raw Basic ID bytes. A gap over 60 seconds begins a new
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
scale, not a navigation instrument. No terrain/basemap data is downloaded.

## Build and installation

Canonical source: `qinda:~/git/QindaSDR.git`; main checkout:
`qinda:~/work_SPaC3/QindaSDR`. The ebuild is in `packaging/gentoo/` and
QindaGentoo as `net-wireless/qindasdr`. Install only through Portage.

Dependencies: Qt 6 Quick/QML, DBus and SQLite support, QindaTK, BlueZ,
`rtl-sdr`, and FlightAware `dump1090`.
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
