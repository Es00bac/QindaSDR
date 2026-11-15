// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include <QByteArray>
#include <QVariantList>
#include <QVector>
#include <QString>
// Host side of the ESP-SDR serial protocol (ESPARGOS esp-sdr, protocol 6).
namespace EspProtocol {
quint32 crc32(const QByteArray&data);
struct Event { enum Kind { Line, Spectrum, Stats, Iq, Error, IqStream } kind=Line; QByteArray data; QString text; int samples=0; qint64 captureUs=0; };
class Decoder {
public:
    QVector<Event> feed(const QByteArray&data);
    void reset(){m_buffer.clear();m_stream=false;m_rawBytes=0;m_iqExpected=false;m_crcErrors=0;}
    // bitsPerSample is 16 for CAP16 (two signed bytes) or 20 for CAP20 (packed 10-bit pairs).
    void expectIq(int bitsPerSample=16){m_iqExpected=true;m_iqBits=bitsPerSample==20?20:16;}
    quint64 crcErrors()const{return m_crcErrors;}
private:
    QByteArray m_buffer;
    bool m_stream=false,m_iqExpected=false;
    int m_rawBytes=0,m_iqBits=16,m_rawSamples=0;
    quint32 m_rawCrc=0;
    qint64 m_captureUs=0;
    quint64 m_crcErrors=0;
};
QVector<double> spectrum(const QByteArray&frame);
// One CRC-checked frame of the ESP32-S3 continuous decimated I/Q stream.
struct StreamFrame { quint32 sequence=0; quint64 sampleIndex=0; int samples=0,bits=0,flags=0,decimation=0,gain=0,shift=0; QByteArray iq8; };
// iq8 receives signed 8-bit (I,-Q) pairs whatever width was transmitted.
bool streamFrame(const QByteArray&frame,StreamFrame&out);
// CAP20 payload: 20 bits per sample, least significant bit first, I in bits 0-9 and -Q in bits 10-19.
QVector<qint16> unpackCap20(const QByteArray&packed,int samples);
struct Limits { bool valid=false; int gainMin=0,gainMax=0,gainStep=1; bool hasBandwidth=false; double bandwidthMin=0,bandwidthMax=0,bandwidthStep=1,bandwidthDefault=0; QVector<int> rates,bits; };
Limits parseLimits(const QString&reply);          // "LIMITS {json}"
QVariantList parseGpio(const QString&reply);      // "GPIO 0:Z 3:0 14:1" -> [{pin,state}]
}
