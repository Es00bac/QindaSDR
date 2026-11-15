// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include <QByteArray>
#include <QString>
#include <QVariantMap>
#include <QVector>
#include <complex>
#include <vector>
// Audio-band data decoders fed with 48 kHz narrow-FM discriminator audio.
namespace Afsk {
// Two-tone non-coherent FSK demodulator with a transition-tracking bit clock.
class Demodulator {
public:
    void configure(double sampleRate, double baud, double markHz, double spaceHz);
    // Returns demodulated bits (true = mark) recovered from this block.
    void process(const float *audio, size_t count, std::vector<bool> &bits);
    void reset();
private:
    std::vector<std::complex<float>> m_mark, m_space;
    std::vector<float> m_history;
    size_t m_write = 0;
    double m_clock = 0, m_increment = 0;
    int m_window = 1, m_stride = 1, m_countdown = 0;
    bool m_level = false;
};
}

namespace Ax25 {
quint16 fcs(const QByteArray &frame);                 // CRC-16/X.25 over the frame without its FCS
struct Frame {
    QString source, destination;
    QStringList path;
    QString info;
    QByteArray raw;
    QString summary() const;
    QVariantMap toMap() const;
};
bool parse(const QByteArray &frameWithoutFcs, Frame &out);
// Encoders exist so ctest can verify the receive path end to end.
QByteArray encodeUi(const QString &source, const QString &destination, const QStringList &path, const QByteArray &info);
std::vector<bool> toNrziBits(const QByteArray &frameWithoutFcs, int leadingFlags = 30);
// Bell 202 1200 baud packet (APRS on 144.390 MHz in North America).
class Decoder {
public:
    Decoder();
    QVector<Frame> process(const float *audio, size_t count);
    void bit(bool level, QVector<Frame> &out);        // NRZI line level
    void reset();
    quint64 badFrames() const { return m_bad; }
private:
    Afsk::Demodulator m_modem;
    std::vector<bool> m_bits;
    QByteArray m_frame;
    quint64 m_bad = 0;
    int m_ones = 0, m_bitCount = 0;
    quint8 m_byte = 0;
    bool m_lastLevel = false, m_inFrame = false;
};
}

namespace Same {
// NOAA Weather Radio / EAS Specific Area Message Encoding headers.
struct Message {
    QString raw, originator, event, eventName, station, issued, duration;
    QStringList areas;
    bool endOfMessage = false;
    QVariantMap toMap() const;
};
bool parse(const QString &header, Message &out);
QString eventName(const QString &code);
std::vector<bool> toBits(const QString &header);      // preamble + header, least significant bit first
class Decoder {
public:
    Decoder();
    QVector<Message> process(const float *audio, size_t count);
    void bit(bool mark, QVector<Message> &out);
    void reset();
private:
    void finish(QVector<Message> &out);
    Afsk::Demodulator m_modem;
    std::vector<bool> m_bits;
    QString m_text, m_lastRaw;
    quint32 m_shift = 0;
    int m_bitCount = 0, m_preamble = 0;
    quint8 m_byte = 0;
    bool m_synced = false;
};
}
