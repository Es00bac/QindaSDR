// SPDX-License-Identifier: LGPL-3.0-or-later
#include "rid_frames.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static unsigned seen, serials, registrations;
static int expected_source;
static const uint8_t mac[6] = {0xaa,0xbb,0xcc,0xdd,0xee,0xff};
static void collect(const ODID_BasicID_data *id, const uint8_t address[6], int rssi, int source) {
    assert(!memcmp(address, mac, 6) && rssi == -63 && source == expected_source);
    assert(!memcmp(id->UASID, id->IDType == 1 ? "TEST-SERIAL" : "TEST-REG", id->IDType == 1 ? 11 : 8));
    ++seen;
    if (id->IDType == 1) ++serials;
    if (id->IDType == 2) ++registrations;
}
int main(void) {
    ODID_UAS_Data uas;
    odid_initUasData(&uas);
    uas.BasicIDValid[0] = uas.BasicIDValid[1] = 1;
    uas.BasicID[0].IDType = 1; uas.BasicID[0].UAType = 2;
    uas.BasicID[1].IDType = 2; uas.BasicID[1].UAType = 2;
    memcpy(uas.BasicID[0].UASID, "TEST-SERIAL", 11);
    memcpy(uas.BasicID[1].UASID, "TEST-REG", 8);
    uint8_t frame[512];
    expected_source = RID_WIFI;
    int n = odid_wifi_build_message_pack_beacon_frame(&uas, (const char*)mac, "TEST", 4, 100, 1, frame, sizeof(frame));
    assert(n > 0);
    rid_wifi(frame, n, -63, collect);
    assert(seen == 2 && serials == 1 && registrations == 1); // No position present.
    unsigned before = seen;
    for (int cut = 0; cut < n; ++cut) rid_wifi(frame, cut, -63, collect);
    assert(seen == before); // A partial IE/pack must not emit even its first Basic ID.
    expected_source = RID_NAN;
    n = odid_wifi_build_message_pack_nan_action_frame(&uas, (const char*)mac, 1, frame, sizeof(frame));
    assert(n > 0);
    rid_wifi(frame, n, -63, collect);
    assert(seen == 4);
    before = seen;
    for (int cut = 0; cut < n; ++cut) rid_wifi(frame, cut, -63, collect);
    assert(seen == before);
    expected_source = RID_BLE;
    uint8_t adv[31] = {30,0x16,0xfa,0xff,0x0d,7};
    ODID_BasicID_encoded encoded;
    assert(encodeBasicIDMessage(&encoded, &uas.BasicID[0]) == ODID_SUCCESS);
    memcpy(adv+6, &encoded, 25);
    rid_ble(adv, sizeof(adv), mac, -63, collect);
    assert(seen == 5);
    for (size_t cut=0; cut<sizeof(adv); ++cut) rid_ble(adv,cut,mac,-63,collect);
    assert(seen == 5);
    adv[4] = 0x0e; rid_ble(adv,sizeof(adv),mac,-63,collect); assert(seen == 5);
    adv[4] = 0x0d; adv[6] = 3; rid_ble(adv,sizeof(adv),mac,-63,collect); assert(seen == 5);
    // Exhaustive short untrusted data lengths with ASan/UBSan in the host check.
    memset(frame,0xff,sizeof(frame));
    for(size_t len=0;len<sizeof(frame);++len) {rid_ble(frame,len,mac,-63,collect);rid_wifi(frame,len,-63,collect);}
    puts("Firmware frame decoding: passed (Beacon, NAN, BLE, truncation, no-GPS identifiers)");
}
