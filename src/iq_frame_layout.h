// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include <cstdint>
#include <cstring>
// Wire format between the qindasdr-rtl helper process and the application.
// Every block of raw unsigned 8-bit I/Q carries the tuning it was captured
// with, so a live retune or dropped block is never misattributed.
// Little-endian, 32-byte header followed by `payloadBytes` of interleaved I/Q.
namespace IqLayout {
constexpr int headerSize = 32;
constexpr char magic[4] = {'Q', 'I', 'Q', '1'};
constexpr uint32_t maxPayload = 1u << 20;
enum Flags : uint16_t {
    Settling = 1,       // captured while the tuner was still changing
    DroppedBefore = 2,  // the helper discarded blocks ahead of this one
    AutoGain = 4        // tuner gain is automatic; gainTenthDb is not meaningful
};
struct Header {
    uint32_t sequence = 0;
    uint64_t centerHz = 0;
    uint32_t sampleRate = 0;
    int16_t gainTenthDb = 0;
    uint16_t flags = 0;
    uint32_t droppedTotal = 0;
    uint32_t payloadBytes = 0;
};
inline void put32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; ++i) p[i] = uint8_t(v >> (8 * i)); }
inline uint32_t get32(const uint8_t *p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
inline void write(const Header &h, uint8_t *out) {
    std::memcpy(out, magic, 4);
    put32(out + 4, h.sequence);
    put32(out + 8, uint32_t(h.centerHz)); put32(out + 12, uint32_t(h.centerHz >> 32));
    put32(out + 16, h.sampleRate);
    out[20] = uint8_t(uint16_t(h.gainTenthDb)); out[21] = uint8_t(uint16_t(h.gainTenthDb) >> 8);
    out[22] = uint8_t(h.flags); out[23] = uint8_t(h.flags >> 8);
    put32(out + 24, h.droppedTotal);
    put32(out + 28, h.payloadBytes);
}
inline bool read(const uint8_t *in, Header &h) {
    if (std::memcmp(in, magic, 4) != 0) return false;
    h.sequence = get32(in + 4);
    h.centerHz = uint64_t(get32(in + 8)) | uint64_t(get32(in + 12)) << 32;
    h.sampleRate = get32(in + 16);
    h.gainTenthDb = int16_t(uint16_t(in[20]) | uint16_t(in[21]) << 8);
    h.flags = uint16_t(in[22]) | uint16_t(in[23]) << 8;
    h.droppedTotal = get32(in + 24);
    h.payloadBytes = get32(in + 28);
    return h.payloadBytes <= maxPayload && h.payloadBytes % 2 == 0 && h.sampleRate > 0;
}
}
