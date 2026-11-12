# QindaSDR ESP32-S3 receiver

Passive 2.4 GHz Wi-Fi Beacon/NAN and Bluetooth legacy/extended Remote ID
receiver. Built against Portage's ESP-IDF 5.5.6 and pinned OpenDroneID core
849c03adbe0cdd68997a462fafab397edcfe53f3 (Apache-2.0).
It is not a general-purpose SDR and does not receive 433/915/1090 MHz.

Target: ESP32-S3, 16 MB quad flash. No PSRAM or board GPIO peripherals are
needed. The native USB port stays a USB Serial/JTAG console; the UART bridge
is not required. This replaces the board's application; it does not coexist
with QindaDeck. The microSD card is never accessed.

All binaries are built and installed through `dev-embedded/qindasdr-esp32-firmware`
in QindaGentoo. Firmware images and a flash manifest live under
`/usr/share/qindasdr/firmware/esp32s3/`. Flashing is a separate, explicitly
requested operation; installing the package never writes a USB device.
Back up all 16 MB and verify the backup before replacement. No eFuses,
secure-boot or flash-encryption settings are changed. A factory partition
avoids stale OTA selection; receiver NVS uses a separate region at 0x400000.

Wi-Fi uses NULL mode, a management-frame filter and channels 1–11, spending
extra time on NAN's channel 6. BLE uses passive extended scanning on both
uncoded and coded PHYs, accepting complete reports only. The shared 2.4 GHz
radio, channel hopping, interference and range impose gaps in coverage.
No access-point connection, active probes, BLE connections, deauthentication,
Remote ID transmission or general payload collection is implemented.

Only received Basic IDs are queued for JSON output. No position is required;
all Basic IDs in a message pack are considered. Frames and information-element
lengths are checked before parsing, including truncated BLE data. The output
preserves serial numbers, registration IDs, UUIDs and session IDs separately.
It does not infer ownership or verify the broadcaster's identity.

USB emits newline-delimited JSON at the console; configure the host for 115200.
`type: rid` reports use `src: wifi|nan|ble`, `mac`, `rssi` and a `basic_id`
array with `id_type`, `ua_type`, `uas_id`. Five-second status messages include
uptime, Wi-Fi/BLE receive counts, queued ID count and dropped queue items.
Only the writer task touches stdout. The queue is bounded at 64 reports.
QindaSDR stores host receipt times, never the board's uptime as a UTC time.

Development configure (does not install): export `IDF_PATH=/usr/share/esp-idf`,
`ODID_SOURCE_DIR` to the pinned core's `libopendroneid`, and
`IDF_COMPONENT_MANAGER=0`. Configure this folder with CMake/Ninja and
`IDF_TARGET=esp32s3`. Build with the actual configured Portage MAKEOPTS job/load
limits. No SDK downloads or Python package installation occur during builds.
