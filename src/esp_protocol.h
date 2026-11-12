// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include <QByteArray>
#include <QVector>
#include <QString>
namespace EspProtocol {
quint32 crc32(const QByteArray&data);
struct Event { enum Kind { Line, Spectrum, Stats, Iq, Error } kind=Line; QByteArray data; QString text; int samples=0; qint64 captureUs=0; };
class Decoder {
public:
    QVector<Event> feed(const QByteArray&data);
    void reset(){m_buffer.clear();m_stream=false;m_rawBytes=0;m_iqExpected=false;m_crcErrors=0;}
    void expectIq(){m_iqExpected=true;}
    quint64 crcErrors()const{return m_crcErrors;}
private:
    QByteArray m_buffer;
    bool m_stream=false,m_iqExpected=false;
    int m_rawBytes=0;
    quint32 m_rawCrc=0;
    qint64 m_captureUs=0;
    quint64 m_crcErrors=0;
};
QVector<double> spectrum(const QByteArray&frame);
}
