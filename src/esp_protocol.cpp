// SPDX-License-Identifier: LGPL-3.0-or-later
#include "esp_protocol.h"
#include <QtEndian>
#include <cstring>
#include <QRegularExpression>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QVariantMap>
namespace EspProtocol {
quint32 crc32(const QByteArray&data){
    quint32 crc=0xffffffff;
    for(auto c:data){crc^=quint8(c);for(int i=0;i<8;++i)crc=(crc>>1)^(0xedb88320u&quint32(-qint32(crc&1)));}
    return ~crc;
}
static bool validEnd(const QByteArray&line){static const QRegularExpression re("^(?:SPECEND|IQSEND)(?: [0-9]+){12}$");return re.match(QString::fromLatin1(line.trimmed())).hasMatch();}
QVector<Event> Decoder::feed(const QByteArray&bytes){
    QVector<Event> out;m_buffer+=bytes;
    if(m_buffer.size()>262144){reset();out.append({Event::Error,{},"ESP-SDR input exceeded buffer limit"});return out;}
    while(!m_buffer.isEmpty()){
        if(m_rawBytes){
            if(m_buffer.size()<m_rawBytes)break;
            const auto raw=m_buffer.first(m_rawBytes);m_buffer.remove(0,m_rawBytes);
            if(crc32(raw)!=m_rawCrc){++m_crcErrors;out.append({Event::Error,{},"I/Q capture checksum failed"});}
            else out.append({Event::Iq,raw,{},m_rawSamples,m_captureUs});
            m_rawBytes=0;continue;
        }
        if(m_stream){
            if(m_buffer.size()<4)break;
            if(m_buffer.startsWith("SPEC")||m_buffer.startsWith("IQSE")){
                const auto nl=m_buffer.indexOf('\n');if(nl<0&&m_buffer.size()<256)break;
                if(nl>=0&&nl<256&&validEnd(m_buffer.first(nl))){out.append({Event::Line,{},QString::fromLatin1(m_buffer.first(nl)).trimmed()});m_buffer.remove(0,nl+1);m_stream=false;continue;}
            }
            const bool spec=m_buffer.startsWith("SPC1"),stats=m_buffer.startsWith("SPS1"),iqs=m_buffer.startsWith("IQS1");
            if(!spec&&!stats&&!iqs){m_buffer.remove(0,1);continue;}
            if((spec||iqs)&&m_buffer.size()<28)break;
            int n=stats?40:32+(1<<std::min(16,int(quint8(m_buffer[26]))));
            if(spec&&(quint8(m_buffer[26])<8||quint8(m_buffer[26])>11||quint8(m_buffer[27])!=2)){++m_crcErrors;m_buffer.remove(0,1);continue;}
            if(iqs){
                // Samples and width come from the header; the payload never exceeds 1024 bytes.
                const int samples=qFromLittleEndian<quint16>(m_buffer.constData()+16),bits=quint8(m_buffer[18]);
                const int payload=samples*bits/4;
                if(samples<1||(bits!=4&&bits!=8&&bits!=16)||payload>1024){++m_crcErrors;m_buffer.remove(0,1);continue;}
                n=24+payload+4;
            }
            if(m_buffer.size()<n){
                int end=m_buffer.indexOf("SPECEND ");if(end<0)end=m_buffer.indexOf("IQSEND ");const int nl=end<0?-1:m_buffer.indexOf('\n',end);
                if(end>0&&nl>=0&&validEnd(m_buffer.mid(end,nl-end))){++m_crcErrors;m_buffer.remove(0,end);continue;}
                break;
            }
            const auto packet=m_buffer.first(n);
            if(crc32(packet.first(n-4))!=qFromLittleEndian<quint32>(packet.constData()+n-4)){++m_crcErrors;m_buffer.remove(0,1);continue;}
            out.append({stats?Event::Stats:iqs?Event::IqStream:Event::Spectrum,packet,{}});m_buffer.remove(0,n);continue;
        }
        const int nl=m_buffer.indexOf('\n');if(nl<0){if(m_buffer.size()>8192){m_buffer.clear();out.append({Event::Error,{},"Oversized ESP-SDR reply"});}break;}
        const auto line=m_buffer.first(nl).trimmed();m_buffer.remove(0,nl+1);
        if(line.startsWith("DATA ")&&m_iqExpected){
            m_iqExpected=false;const auto parts=line.split(' ');bool a=false,b=false,c=false;
            const int samples=parts.value(1).toInt(&a);const auto crc=parts.value(2).toUInt(&b,16);const auto us=parts.value(3).toLongLong(&c);
            if(parts.size()!=4||!a||!b||!c||samples<1||samples>16380||us<0){out.append({Event::Error,{},"Invalid I/Q capture header"});continue;}
            m_rawBytes=(samples*m_iqBits+7)/8;m_rawSamples=samples;m_rawCrc=crc;m_captureUs=us;continue;
        }
        if(line.startsWith("SPEC ")||line.startsWith("IQS "))m_stream=true;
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
bool streamFrame(const QByteArray&frame,StreamFrame&out){
    if(frame.size()<28||!frame.startsWith("IQS1"))return false;
    out.sequence=qFromLittleEndian<quint32>(frame.constData()+4);
    out.sampleIndex=qFromLittleEndian<quint64>(frame.constData()+8);
    out.samples=qFromLittleEndian<quint16>(frame.constData()+16);
    out.bits=quint8(frame[18]);out.flags=quint8(frame[19]);
    out.decimation=qFromLittleEndian<quint16>(frame.constData()+20);
    out.gain=quint8(frame[22]);out.shift=quint8(frame[23]);
    const int payload=out.samples*out.bits/4;
    if(out.samples<1||(out.bits!=4&&out.bits!=8&&out.bits!=16)||frame.size()!=24+payload+4)return false;
    const char*data=frame.constData()+24;
    out.iq8.resize(out.samples*2);
    if(out.bits==8)std::memcpy(out.iq8.data(),data,size_t(out.samples)*2);
    else if(out.bits==16)for(int i=0;i<out.samples*2;++i)out.iq8[i]=char(qFromLittleEndian<qint16>(data+2*i)>>8);
    else for(int i=0;i<out.samples;++i){
        // Four-bit components: I in the low nibble, Q in the high nibble, both signed.
        const quint8 byte=quint8(data[i]);
        out.iq8[2*i]=char(qint8(quint8(byte<<4)));out.iq8[2*i+1]=char(qint8(byte&0xf0));
    }
    return true;
}
QVector<qint16> unpackCap20(const QByteArray&packed,int samples){
    QVector<qint16> out;
    if(samples<1||packed.size()<(samples*20+7)/8)return out;
    out.resize(samples*2);
    const auto*bytes=reinterpret_cast<const quint8*>(packed.constData());
    for(int i=0;i<samples*2;++i){
        const int bit=i*10,byte=bit/8,shift=bit%8;
        const quint32 word=quint32(bytes[byte])|(byte+1<packed.size()?quint32(bytes[byte+1])<<8:0)|(byte+2<packed.size()?quint32(bytes[byte+2])<<16:0);
        const int value=int((word>>shift)&0x3ff);
        out[i]=qint16(value>=512?value-1024:value);
    }
    return out;
}
Limits parseLimits(const QString&reply){
    Limits limits;
    if(!reply.startsWith("LIMITS "))return limits;
    const auto object=QJsonDocument::fromJson(reply.mid(7).toUtf8()).object();
    const auto gain=object.value("gain").toArray();
    if(gain.size()<3)return limits;
    limits.valid=true;limits.gainMin=gain[0].toInt();limits.gainMax=gain[1].toInt();limits.gainStep=std::max(1,gain[2].toInt());
    const auto bandwidth=object.value("bandwidth").toArray();
    if(bandwidth.size()>=4){
        limits.hasBandwidth=true;limits.bandwidthMin=bandwidth[0].toDouble();limits.bandwidthMax=bandwidth[1].toDouble();
        limits.bandwidthStep=std::max(0.1,bandwidth[2].toDouble());limits.bandwidthDefault=bandwidth[3].toDouble();
    }
    for(const auto&v:object.value("rates").toArray())limits.rates.append(v.toInt());
    for(const auto&v:object.value("bits").toArray())limits.bits.append(v.toInt());
    return limits;
}
QVariantList parseGpio(const QString&reply){
    QVariantList pins;
    if(!reply.startsWith("GPIO"))return pins;
    static const QRegularExpression re("^([0-9]{1,2}):([Z01])$");
    for(const auto&field:reply.mid(4).split(' ',Qt::SkipEmptyParts)){
        const auto match=re.match(field);
        if(match.hasMatch())pins.append(QVariantMap{{"pin",match.captured(1).toInt()},{"state",match.captured(2)}});
    }
    return pins;
}
}
