// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include "radio_dsp.h"
#include <QString>
#include <QVariantMap>
// Radio Data System / RBDS decoder for broadcast FM (IEC 62106). It reports
// only blocks whose checkword matches exactly; no error correction is applied.
namespace Rds {
constexpr double bitRate = 1187.5;
quint16 checkword(quint16 data, int offset);        // offset 0..4 = A, B, C, D, C'
quint32 encodeBlock(quint16 data, int offset);       // 26-bit block, information first
int blockType(quint32 block26);                      // -1 when the syndrome matches no offset
QString programType(int pty, bool rbds);
QString callSign(quint16 pi);                        // North American RBDS call letters, if derivable

struct Station {
    quint16 pi = 0;
    bool havePi = false, trafficProgram = false, rbds = true;
    int programType = -1;
    QString name, text, clock;       // PS, RadioText, UTC clock from group 4A
    quint64 groups = 0, blocks = 0, blockErrors = 0;
    bool synced = false;
    QVariantMap toMap() const;
};

// Turns checked 26-bit blocks into station data.
class GroupParser {
public:
    void reset();
    void block(quint16 data, int type, bool valid);  // type 0..4, in transmission order
    const Station &station() const { return m_station; }
    bool takeChanged() { const bool c = m_changed; m_changed = false; return c; }
private:
    void group();
    Station m_station;
    quint16 m_data[4] = {};
    bool m_valid[4] = {}, m_versionB = false, m_changed = false;
    QChar m_ps[8], m_psCandidate[8];
    QChar m_rt[64];
    int m_rtFlag = -1, m_psSeen = 0, m_candidateCount = 0;
    quint16 m_candidate = 0;
};

class Decoder {
public:
    void reset();
    // Complex baseband centred on the 57 kHz subcarrier.
    void process(const Sdr::cf *samples, size_t count, double rate);
    // Demodulated differential-decoded bits, for tests and other front ends.
    void bit(bool value);
    const Station &station() const { return m_parser.station(); }
    bool synced() const { return m_synced; }
    bool takeChanged() { const bool sync = m_synced != m_reportedSync; m_reportedSync = m_synced; return m_parser.takeChanged() || sync; }
private:
    void chip(float value);
    GroupParser m_parser;
    // carrier and clock recovery
    double m_rate = 0, m_phase = 0, m_frequency = 0, m_clock = 0, m_power = 1e-6;
    float m_previousSample = 0, m_lastChip = 0, m_middle = 0;
    bool m_half = false;
    // biphase pairing
    float m_chips[2] = {0, 0}, m_energy[2] = {0, 0};
    int m_chipCount = 0, m_pairing = 0;
    bool m_previousBit = false;
    // block synchronisation
    quint32 m_shift = 0;
    int m_bitsUntilBlock = 0, m_expected = 0, m_badBlocks = 0, m_lastType = -1;
    qint64 m_bitIndex = 0, m_lastValidBit = -1;
    bool m_synced = false, m_reportedSync = false;
};
}
