# QindaSDR

Native Qt Quick app using `import QindaTK as Tk`, theme roles and Tk layout
primitives. Keep controls accessible; never fabricate live radio data.
Source of truth is qinda's `~/git/QindaSDR.git`, with the main checkout in
`~/work_SPaC3/QindaSDR`. Commit and push source before laptop delivery.

Use only the selected model; no model workers or delegated reviews without
a fresh direct user request. All installation goes through Portage and the
QindaGentoo workflow. Inherit Portage MAKEOPTS unchanged. Direct development
builds must use the actual configured job/load limits from
`portageq envvar MAKEOPTS`; do not lower them without explicit permission.

Test the DSP and data integrity with ctest. Verify both UI modes with --check,
--grab and --report and inspect the screenshots. Keep receiver subprocesses
owned by the application; never kill another program to acquire the radio.

The RTL-SDR is owned by the `qindasdr-rtl` helper process (framed I/Q out,
tuner commands in); keep tuner control there and DSP in the engine thread.
Levels are relative dBFS; do not present them as calibrated power. Decoders
report only checksum- or format-valid data. The assistant must stay
receive-only: no tool for the bias tee, GPIO, firmware or deletion, and
`--check` must never read or store its API key or reach the network.
ESP-SDR behaviour is defined by the pinned upstream protocol documents;
confirm changes on hardware and keep the simulated firmware in
`tests/esp_session_test.cpp` matching what the board actually replies.

