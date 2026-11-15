// SPDX-License-Identifier: LGPL-3.0-or-later
#include "rds.h"
#include <algorithm>
#include <cmath>
#include <numbers>
namespace Rds {
namespace {
// Offset words A, B, C, D, C' (IEC 62106 annex A) and generator
// g(x) = x^10 + x^8 + x^7 + x^5 + x^4 + x^3 + 1.
constexpr quint16 offsets[5] = {0x0FC, 0x198, 0x168, 0x1B4, 0x350};
constexpr quint32 generator = 0x5B9;
quint16 remainder(quint32 value, int bits) {
    quint32 reg = 0;
    for (int i = bits - 1; i >= 0; --i) {
        reg = (reg << 1) | ((value >> i) & 1);
        if (reg & 0x400) reg ^= generator;
    }
    return quint16(reg & 0x3ff);
}
int position(int type) { return type == 4 ? 2 : type; }
QChar character(quint8 code) { return code >= 0x20 && code < 0x7f ? QChar(code) : QChar(' '); }
QString trimmedRight(const QChar *text, int length) {
    QString s(text, length);
    while (!s.isEmpty() && s.back().isSpace()) s.chop(1);
    return s;
}
}

quint16 checkword(quint16 data, int offset) { return remainder(quint32(data) << 10, 26) ^ offsets[std::clamp(offset, 0, 4)]; }
quint32 encodeBlock(quint16 data, int offset) { return (quint32(data) << 10) | checkword(data, offset); }
int blockType(quint32 block26) {
    // A valid block leaves exactly its offset word as the remainder.
    const quint16 syndrome = remainder(block26 & 0x3ffffff, 26);
    for (int t = 0; t < 5; ++t) if (syndrome == offsets[t]) return t;
    return -1;
}
QString programType(int pty, bool rbds) {
    static const char *us[32] = {"", "News", "Information", "Sports", "Talk", "Rock", "Classic rock", "Adult hits", "Soft rock", "Top 40",
        "Country", "Oldies", "Soft", "Nostalgia", "Jazz", "Classical", "Rhythm and blues", "Soft R&B", "Foreign language", "Religious music",
        "Religious talk", "Personality", "Public", "College", "Spanish talk", "Spanish music", "Hip-hop", "", "", "Weather", "Emergency test", "Emergency"};
    static const char *world[32] = {"", "News", "Current affairs", "Information", "Sport", "Education", "Drama", "Culture", "Science", "Varied",
        "Pop music", "Rock music", "Easy listening", "Light classical", "Serious classical", "Other music", "Weather", "Finance", "Children's",
        "Social affairs", "Religion", "Phone-in", "Travel", "Leisure", "Jazz", "Country", "National music", "Oldies", "Folk", "Documentary", "Alarm test", "Alarm"};
    if (pty < 0 || pty > 31) return {};
    return QString::fromLatin1(rbds ? us[pty] : world[pty]);
}
QString callSign(quint16 pi) {
    // RBDS encodes four-letter K and W calls arithmetically. Three-letter
    // calls and network codes use tables this decoder does not guess at.
    int n;
    QChar first;
    if (pi >= 0x1000 && pi <= 0x54A7) { n = pi - 0x1000; first = 'K'; }
    else if (pi >= 0x54A8 && pi <= 0x994F) { n = pi - 0x54A8; first = 'W'; }
    else return {};
    return QString(first) + QChar('A' + n / 676) + QChar('A' + (n / 26) % 26) + QChar('A' + n % 26);
}
QVariantMap Station::toMap() const {
    QVariantMap m{{"synced", synced}, {"havePi", havePi}, {"name", name}, {"text", text}, {"clock", clock},
        {"groups", qulonglong(groups)}, {"blocks", qulonglong(blocks)}, {"blockErrors", qulonglong(blockErrors)}, {"trafficProgram", trafficProgram}};
    if (havePi) {
        m.insert("pi", QString::number(pi, 16).toUpper().rightJustified(4, '0'));
        m.insert("callSign", rbds ? callSign(pi) : QString());
    }
    if (programType >= 0) m.insert("programType", Rds::programType(programType, rbds));
    return m;
}

void GroupParser::reset() {
    const bool rbds = m_station.rbds;
    m_station = Station{};
    m_station.rbds = rbds;
    std::fill(std::begin(m_valid), std::end(m_valid), false);
    std::fill(std::begin(m_ps), std::end(m_ps), QChar(' '));
    std::fill(std::begin(m_rt), std::end(m_rt), QChar(' '));
    m_rtFlag = -1; m_psSeen = 0; m_changed = true; m_candidate = 0; m_candidateCount = 0;
}
void GroupParser::block(quint16 data, int type, bool valid) {
    ++m_station.blocks;
    if (!valid) ++m_station.blockErrors;
    const int index = position(type);
    if (index == 0) std::fill(std::begin(m_valid), std::end(m_valid), false);
    m_data[index] = data;
    m_valid[index] = valid;
    if (index == 3) group();
}
void GroupParser::group() {
    if (m_valid[0]) {
        // A corrupted block passes the checkword about once in a thousand, so
        // a station identity is only adopted after it repeats.
        const quint16 pi = m_data[0];
        if (m_station.havePi && pi == m_station.pi) m_candidateCount = 0;
        else if (pi != m_candidate) { m_candidate = pi; m_candidateCount = 1; }
        else if (++m_candidateCount >= (m_station.havePi ? 3 : 2)) {
            if (m_station.havePi) {
                const bool rbds = m_station.rbds;
                const auto blocks = m_station.blocks, errors = m_station.blockErrors;
                reset();
                m_station.rbds = rbds; m_station.blocks = blocks; m_station.blockErrors = errors;
            }
            m_station.pi = pi; m_station.havePi = true; m_candidateCount = 0; m_changed = true;
        }
        if (m_station.havePi && pi != m_station.pi) return;      // do not mix another identity's data in
    }
    if (!m_valid[1]) return;
    ++m_station.groups;
    const quint16 b = m_data[1];
    const int type = b >> 12, pty = (b >> 5) & 31;
    const bool versionB = b & 0x800, tp = b & 0x400;
    if (pty != m_station.programType || tp != m_station.trafficProgram) { m_station.programType = pty; m_station.trafficProgram = tp; m_changed = true; }
    if (type == 0 && m_valid[3]) {
        // A name is published only from segments 0-3 received in order in one
        // pass. Many stations alternate the name with other text ("KOSI",
        // "101.1"); mixing passes would show halves of two different strings.
        const int segment = b & 3;
        if (segment == 0) m_psSeen = 0;
        if (m_psSeen == (1 << segment) - 1) {
            m_ps[segment * 2] = character(m_data[3] >> 8);
            m_ps[segment * 2 + 1] = character(m_data[3] & 0xff);
            m_psSeen |= 1 << segment;
        } else m_psSeen = 0x100;             // a segment was missed: wait for the next pass
        if (m_psSeen == 0xf) {
            const QString name = trimmedRight(m_ps, 8).trimmed();
            if (name != m_station.name) { m_station.name = name; m_changed = true; }
            m_psSeen = 0x100;
        }
    } else if (type == 2) {
        const int flag = (b >> 4) & 1, segment = b & 15;
        if (flag != m_rtFlag) { std::fill(std::begin(m_rt), std::end(m_rt), QChar(' ')); m_rtFlag = flag; }
        auto put = [&](int at, quint16 word) {
            for (int i = 0; i < 2; ++i) {
                const quint8 code = i ? word & 0xff : word >> 8;
                m_rt[at + i] = code == 0x0d ? QChar('\r') : character(code);
            }
        };
        if (!versionB) { if (m_valid[2]) put(segment * 4, m_data[2]); if (m_valid[3]) put(segment * 4 + 2, m_data[3]); }
        else if (m_valid[3]) put(segment * 2, m_data[3]);
        int length = 0;
        while (length < 64 && m_rt[length] != QChar('\r')) ++length;
        const QString text = trimmedRight(m_rt, length);
        if (text != m_station.text) { m_station.text = text; m_changed = true; }
    } else if (type == 4 && !versionB && m_valid[2] && m_valid[3]) {
        const int mjd = ((b & 3) << 15) | (m_data[2] >> 1);
        const int hour = ((m_data[2] & 1) << 4) | (m_data[3] >> 12), minute = (m_data[3] >> 6) & 63;
        if (mjd > 15079 && hour < 24 && minute < 60) {
            const int y = int((mjd - 15078.2) / 365.25);
            const int m = int((mjd - 14956.1 - int(y * 365.25)) / 30.6001);
            const int day = mjd - 14956 - int(y * 365.25) - int(m * 30.6001);
            const int k = (m == 14 || m == 15) ? 1 : 0;
            const QString clock = QString("%1-%2-%3 %4:%5 UTC").arg(1900 + y + k).arg(m - 1 - k * 12, 2, 10, QChar('0'))
                .arg(day, 2, 10, QChar('0')).arg(hour, 2, 10, QChar('0')).arg(minute, 2, 10, QChar('0'));
            if (clock != m_station.clock) { m_station.clock = clock; m_changed = true; }
        }
    }
    if (m_station.groups % 16 == 1) m_changed = true;   // keep counters fresh in the UI
}

void Decoder::reset() {
    m_parser.reset();
    m_rate = 0; m_phase = 0; m_frequency = 0; m_clock = 0; m_power = 1e-6;
    m_previousSample = 0; m_lastChip = 0; m_middle = 0; m_half = false;
    m_energy[0] = m_energy[1] = 0; m_chipCount = 0; m_pairing = 0; m_previousBit = false;
    m_shift = 0; m_bitsUntilBlock = 0; m_expected = 0; m_badBlocks = 0; m_lastType = -1;
    m_bitIndex = 0; m_lastValidBit = -1; m_synced = false;
}
void Decoder::process(const Sdr::cf *samples, size_t count, double rate) {
    if (rate != m_rate) { m_rate = rate; m_clock = 1; m_frequency = 0; }
    const double halfChip = rate / (4 * bitRate);       // two strobes per 2375 Hz chip
    const double natural = 2 * std::numbers::pi * 30 / rate, alpha = 1.414 * natural, beta = natural * natural;
    const double limit = 2 * std::numbers::pi * 40 / rate;
    for (size_t i = 0; i < count; ++i) {
        // Costas loop: the 57 kHz carrier is suppressed, so lock to the data axis.
        const Sdr::cf z = samples[i] * std::polar(1.0f, float(-m_phase));
        m_power += (std::norm(z) - m_power) * 0.001;
        const double error = z.real() * z.imag() / m_power;
        m_frequency = std::clamp(m_frequency + beta * error, -limit, limit);
        m_phase = std::remainder(m_phase + m_frequency + alpha * error, 2 * std::numbers::pi);
        const float current = z.real();
        while (m_clock <= 1.0) {
            const float value = m_previousSample + (current - m_previousSample) * float(m_clock);
            double adjust = 0;
            if (m_half) m_middle = value;
            else {
                // Gardner timing error; positive means the strobe is late.
                adjust = -0.03 * std::clamp((value - m_lastChip) * m_middle / m_power, -1.0, 1.0);
                m_lastChip = value;
                chip(value);
            }
            m_half = !m_half;
            m_clock += halfChip * (1 + adjust);
        }
        m_clock -= 1.0;
        m_previousSample = current;
    }
}
void Decoder::chip(float value) {
    // A biphase symbol is two opposite chips. The correct pairing always has
    // opposite chips, so it carries more difference energy than the other.
    const float difference = m_chips[0] - value;
    const int pairing = m_chipCount & 1;
    m_energy[pairing] += std::abs(difference);
    if (pairing == m_pairing) {
        const bool raw = difference > 0;
        bit(raw != m_previousBit);       // differential decoding removes the phase ambiguity
        m_previousBit = raw;
    }
    m_chips[0] = value;
    if (++m_chipCount % 128 == 0) {
        if (m_energy[1 - m_pairing] > 1.25f * m_energy[m_pairing]) m_pairing = 1 - m_pairing;
        m_energy[0] *= 0.5f; m_energy[1] *= 0.5f;
    }
}
void Decoder::bit(bool value) {
    m_shift = ((m_shift << 1) | (value ? 1 : 0)) & 0x3ffffff;
    ++m_bitIndex;
    if (!m_synced) {
        const int type = blockType(m_shift);
        if (type < 0) return;
        // Two error-free blocks the right distance apart establish block sync.
        if (m_lastValidBit >= 0) {
            const qint64 distance = m_bitIndex - m_lastValidBit;
            if (distance % 26 == 0 && distance <= 26 * 6 && (position(m_lastType) + distance / 26) % 4 == position(type)) {
                m_synced = true; m_badBlocks = 0; m_bitsUntilBlock = 26; m_expected = (position(type) + 1) % 4;
                m_parser.block(quint16(m_shift >> 10), type, true);
                return;
            }
        }
        m_lastValidBit = m_bitIndex; m_lastType = type;
        return;
    }
    if (--m_bitsUntilBlock > 0) return;
    m_bitsUntilBlock = 26;
    const int type = blockType(m_shift);
    const bool valid = type >= 0 && position(type) == m_expected;
    m_parser.block(quint16(m_shift >> 10), valid ? type : m_expected, valid);
    m_badBlocks = valid ? std::max(0, m_badBlocks - 1) : m_badBlocks + 2;
    m_expected = (m_expected + 1) % 4;
    if (m_badBlocks > 40) { m_synced = false; m_lastValidBit = -1; }
}
}
