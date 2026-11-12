// SPDX-License-Identifier: LGPL-3.0-or-later
#include "esp_protocol.h"
#include <QtEndian>
#include <QRegularExpression>
namespace EspProtocol {
quint32 crc32(const QByteArray&data){
    quint32 crc=0xffffffff;
    for(auto c:data){crc^=quint8(c);for(int i=0;i<8;++i)crc=(crc>>1)^(0xedb88320u&quint32(-qint32(crc&1)));}
    return ~crc;
}
static bool validEnd(const QByteArray&line){static const QRegularExpression re("^SPECEND(?: [0-9]+){12}$");return re.match(QString::fromLatin1(line.trimmed())).hasMatch();}
QVector<Event> Decoder::feed(const QByteArray&bytes){
    QVector<Event> out;m_buffer+=bytes;
    if(m_buffer.size()>262144){reset();out.append({Event::Error,{},"ESP-SDR input exceeded buffer limit"});return out;}
    while(!m_buffer.isEmpty()){
        if(m_rawBytes){
            if(m_buffer.size()<m_rawBytes)break;
            const auto raw=m_buffer.first(m_rawBytes);m_buffer.remove(0,m_rawBytes);
            if(crc32(raw)!=m_rawCrc){++m_crcErrors;out.append({Event::Error,{},"I/Q capture checksum failed"});}
            else out.append({Event::Iq,raw,{},m_rawBytes/2,m_captureUs});
            m_rawBytes=0;continue;
        }
        if(m_stream){
            if(m_buffer.size()<4)break;
            if(m_buffer.startsWith("SPEC")){
                const auto nl=m_buffer.indexOf('\n');if(nl<0&&m_buffer.size()<256)break;
                if(nl>=0&&nl<256&&validEnd(m_buffer.first(nl))){out.append({Event::Line,{},QString::fromLatin1(m_buffer.first(nl)).trimmed()});m_buffer.remove(0,nl+1);m_stream=false;continue;}
            }
            const bool spec=m_buffer.startsWith("SPC1"),stats=m_buffer.startsWith("SPS1");
            if(!spec&&!stats){m_buffer.remove(0,1);continue;}
            if(spec&&m_buffer.size()<28)break;
            int n=stats?40:32+(1<<std::min(16,int(quint8(m_buffer[26]))));
            if(spec&&(quint8(m_buffer[26])<8||quint8(m_buffer[26])>11||quint8(m_buffer[27])!=2)){++m_crcErrors;m_buffer.remove(0,1);continue;}
            if(m_buffer.size()<n){
                const int end=m_buffer.indexOf("SPECEND ");const int nl=end<0?-1:m_buffer.indexOf('\n',end);
                if(end>0&&nl>=0&&validEnd(m_buffer.mid(end,nl-end))){++m_crcErrors;m_buffer.remove(0,end);continue;}
                break;
            }
            const auto packet=m_buffer.first(n);
            if(crc32(packet.first(n-4))!=qFromLittleEndian<quint32>(packet.constData()+n-4)){++m_crcErrors;m_buffer.remove(0,1);continue;}
            out.append({stats?Event::Stats:Event::Spectrum,packet,{}});m_buffer.remove(0,n);continue;
        }
        const int nl=m_buffer.indexOf('\n');if(nl<0){if(m_buffer.size()>8192){m_buffer.clear();out.append({Event::Error,{},"Oversized ESP-SDR reply"});}break;}
        const auto line=m_buffer.first(nl).trimmed();m_buffer.remove(0,nl+1);
        if(line.startsWith("DATA ")&&m_iqExpected){
            m_iqExpected=false;const auto parts=line.split(' ');bool a=false,b=false,c=false;
            const int samples=parts.value(1).toInt(&a);const auto crc=parts.value(2).toUInt(&b,16);const auto us=parts.value(3).toLongLong(&c);
            if(parts.size()!=4||!a||!b||!c||samples<1||samples>16380||us<0){out.append({Event::Error,{},"Invalid I/Q capture header"});continue;}
            m_rawBytes=samples*2;m_rawCrc=crc;m_captureUs=us;continue;
        }
        if(line.startsWith("SPEC "))m_stream=true;
        out.append({Event::Line,{},QString::fromLatin1(line)});
    }
    return out;
}
QVector<double> spectrum(const QByteArray&frame){
    if(frame.size()<32||!frame.startsWith("SPC1"))return {};
    const int log=quint8(frame[26]);if(log<8||log>11||quint8(frame[27])!=2)return {};
    const int n=1<<log;if(frame.size()!=n+32)return {};
    QVector<double> bins(n);
    // Reverse the firmware's frequency sense and center DC. The documented
    // Q15/Hann power normalization is independent of FFT length; not dBm.
    for(int i=0;i<n;++i)bins[i]=quint8(frame[28+(n/2-i+n)%n])/2.0-84.3;
    return bins;
}
}
