# QindaSDR

A native QindaTK signal observatory for an RTL-SDR receiver. Aircraft mode
decodes locally received ADS-B / Mode S messages on 1090 MHz; spectrum mode
shows a tunable 2.048 MHz slice and a scrolling waterfall. There are no online
aircraft feeds, synthetic targets, network listeners or background services.

Launch **QindaSDR** from the application menu or run `qindasdr`.
Only one mode can own the USB radio at a time. Switching modes releases the
previous receiver process. Closing the window stops its child receiver.
The last mode, frequency and gain are saved in per-user QSettings.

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

Dependencies: Qt 6 Quick/QML, QindaTK, `rtl-sdr`, and FlightAware `dump1090`.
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

The core test exercises signed complex tones, dBFS normalization, DC removal,
incomplete sample blocks, missing telemetry, coordinate validation and expiry.

License: LGPL-3.0-or-later. The independently installed receiver tools retain
their own licenses.
