// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "opendroneid.h"
typedef void (*rid_emit_fn)(const ODID_BasicID_data *, const uint8_t mac[6], int rssi, int source);
enum { RID_WIFI = 1, RID_NAN = 2, RID_BLE = 3 };
void rid_ble(const uint8_t *data, size_t len, const uint8_t mac[6], int rssi, rid_emit_fn emit);
void rid_wifi(const uint8_t *data, size_t len, int rssi, rid_emit_fn emit);
