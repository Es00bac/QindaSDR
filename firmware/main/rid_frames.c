// SPDX-License-Identifier: LGPL-3.0-or-later
#include "rid_frames.h"
#include <string.h>

static void message(const uint8_t *p, size_t n, const uint8_t mac[6], int rssi, int src, rid_emit_fn emit) {
    if (n != ODID_MESSAGE_SIZE || (p[0] >> 4) != 0 || (p[0] & 15) < 1 || (p[0] & 15) > 2) return;
    ODID_BasicID_encoded encoded;
    ODID_BasicID_data id;
    memcpy(&encoded, p, sizeof(encoded));
    if (decodeBasicIDMessage(&id, &encoded) == ODID_SUCCESS && id.IDType >= 1 && id.IDType <= 4)
        emit(&id, mac, rssi, src);
}
static void payload(const uint8_t *p, size_t n, const uint8_t mac[6], int rssi, int src, rid_emit_fn emit) {
    if (!n) return;
    if ((p[0] >> 4) != 15) { message(p, n, mac, rssi, src, emit); return; }
    if (n < 3 || (p[0] & 15) < 1 || (p[0] & 15) > 2 || p[1] != 25 || !p[2] || p[2] > 9 || n != 3u + 25u * p[2]) return;
    for (size_t i = 0; i < p[2]; ++i) message(p + 3 + i * 25, 25, mac, rssi, src, emit);
}
void rid_ble(const uint8_t *data, size_t len, const uint8_t mac[6], int rssi, rid_emit_fn emit) {
    for (size_t pos = 0; pos < len;) {
        size_t n = data[pos];
        if (!n || n > len - pos - 1) return;
        const uint8_t *field = data + pos + 1;
        if (n >= 5 && field[0] == 0x16 && field[1] == 0xfa && field[2] == 0xff && field[3] == 0x0d)
            payload(field + 5, n - 5, mac, rssi, RID_BLE, emit);
        pos += n + 1;
    }
}
void rid_wifi(const uint8_t *data, size_t len, int rssi, rid_emit_fn emit) {
    if (len < 24) return;
    if ((data[0] & 0xfc) == 0xd0) {
        ODID_UAS_Data uas;
        char mac[6];
        odid_initUasData(&uas);
        if (odid_wifi_receive_message_pack_nan_action_frame(&uas, mac, data, len) != 0) return;
        for (int i = 0; i < ODID_BASIC_ID_MAX_MESSAGES; ++i)
            if (uas.BasicIDValid[i] && uas.BasicID[i].IDType >= 1 && uas.BasicID[i].IDType <= 4)
                emit(&uas.BasicID[i], (const uint8_t *)mac, rssi, RID_NAN);
    } else if ((data[0] & 0xfc) == 0x80 && len >= 36) {
        for (size_t pos = 36; pos + 2 <= len;) {
            const uint8_t *ie = data + pos;
            size_t n = ie[1];
            if (n > len - pos - 2) return;
            if (ie[0] == 0xdd && n >= 5 && ie[5] == 0x0d &&
                ((!memcmp(ie + 2, "\xfa\x0b\xbc", 3)) || (!memcmp(ie + 2, "\x90\x3a\xe6", 3))))
                payload(ie + 7, n - 5, data + 10, rssi, RID_WIFI, emit);
            pos += n + 2;
        }
    }
}
