// SPDX-License-Identifier: LGPL-3.0-or-later
#include "esp_protocol.h"
#include <QtEndian>
#include <cstdio>
#include <cmath>
using namespace EspProtocol;
static QByteArray frame(int n,quint32 seq){
    QByteArray b(32+n,0);b.replace(0,4,"SPC1");qToLittleEndian(seq,b.data()+4);b[26]=char(int(std::log2(n)));b[27]=2;
    for(int i=0;i<n;++i)b[28+i]=char(i%200);
    qToLittleEndian(crc32(b.first(b.size()-4)),b.data()+b.size()-4);return b;
}
int main(){
    int failures=0;auto check=[&](bool ok,const char*msg){if(!ok){++failures;std::fprintf(stderr,"FAIL: %s\n",msg);}};
    check(crc32("123456789")==0xcbf43926u,"standard zlib CRC32 test vector");
    Decoder d;auto f=frame(1024,0);auto head=QByteArray("SPEC 1024 40000000 12288 2437\n");
    QVector<Event>events;const auto wire=head+f;
    for(char c:wire)events+=d.feed(QByteArray(1,c));
    check(events.size()==2&&events[1].kind==Event::Spectrum&&d.crcErrors()==0,"bytewise USB fragmentation");
    const auto bins=spectrum(f);check(bins.size()==1024&&std::abs(bins[512]+84.3)<.001,"power scale and FFT centering");
    check(std::abs(bins[511]-(.5-84.3))<.001,"RF frequency sense is conjugated");
    auto bad=f;bad[100]^=1;events=d.feed(bad+frame(1024,2));
    check(d.crcErrors()==1&&events.size()==1&&events[0].kind==Event::Spectrum,"corrupt spectrum excluded, next valid frame recovered");
    const QByteArray end="SPECEND 0 0 1 100 200 0 0 1 0 0 1 1\n";
    events=d.feed(f.first(60)+end);
    check(events.size()==1&&events[0].kind==Event::Line&&events[0].text.startsWith("SPECEND"),"recover terminal record after truncated frame");
    d.reset();d.feed(head);auto malformed=f;malformed[26]=31;events=d.feed(malformed+f);
    check(events.size()==1&&events[0].kind==Event::Spectrum,"invalid FFT size cannot force oversized allocation");
    d.reset();d.expectIq();QByteArray iq=QByteArray::fromHex("0180ff7f0002aabb");
    auto iqHead=QByteArray("DATA 4 ")+QByteArray::number(crc32(iq),16)+" 1\n";
    check(d.feed(iqHead+iq.first(3)).isEmpty(),"raw IQ waits for complete binary payload");
    events=d.feed(iq.mid(3));check(events.size()==1&&events[0].kind==Event::Iq&&events[0].data==iq&&events[0].samples==4,"signed raw IQ bytes preserved with CRC");
    d.reset();d.expectIq();auto corrupt=iq;corrupt[0]^=1;events=d.feed(iqHead+corrupt);
    check(events.size()==1&&events[0].kind==Event::Error,"corrupt IQ never saved as verified");
    d.reset();d.feed(head);QByteArray stats(40,0);stats.replace(0,4,"SPS1");qToLittleEndian(quint16(115),stats.data()+8);qToLittleEndian(crc32(stats.first(36)),stats.data()+36);
    events=d.feed(stats);check(events.size()==1&&events[0].kind==Event::Stats,"coverage statistics have their own CRC frame");
    d.reset();events=d.feed(QByteArray(262145,'x'));check(events.size()==1&&events[0].kind==Event::Error,"bounded receiver input");
    std::printf("ESP-SDR framing verification: %s\n",failures?"FAILED":"passed");return failures?1:0;
}
