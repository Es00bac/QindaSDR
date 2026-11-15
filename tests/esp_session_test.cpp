// SPDX-License-Identifier: LGPL-3.0-or-later
// Drives an ESP-SDR session against a simulated firmware written from the
// published protocol documents (esp-sdr a8eaac1: protocol.md, rx-controls.md,
// spectrum.md, iq-stream.md). It verifies this client's sequencing and
// framing; it cannot prove the behaviour of real hardware.
#include "esp_spectrum.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QThread>
#include <QtEndian>
#include <QFile>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <cmath>
#include <cstdio>
using namespace EspProtocol;
class FakeFirmware:public EspLink {
public:
    QStringList commands;
    bool supportsStream=true,busy=false;
    QString streaming;              // "", "SPEC" or "IQS"
    QTimer timer;
    quint32 sequence=0;
    quint64 sampleIndex=0;
    int fft=1024,rate=40000000,decimation=64,frequency=2437,fofs=0,stops=0;
    QString gain="HARDWARE",gpio14="Z";
    double bandwidth=0;
    FakeFirmware(){
        timer.setInterval(8);
        connect(&timer,&QTimer::timeout,this,[this]{
            if(streaming=="SPEC"){
                QByteArray b(32+fft,0);b.replace(0,4,"SPC1");qToLittleEndian(sequence++,b.data()+4);b[26]=char(int(std::log2(fft)));b[27]=2;
                for(int i=0;i<fft;++i)b[28+i]=char(40+(i==fft/4?100:0));
                qToLittleEndian(crc32(b.first(b.size()-4)),b.data()+b.size()-4);
                QByteArray stats(40,0);stats.replace(0,4,"SPS1");qToLittleEndian(quint16(42),stats.data()+8);qToLittleEndian(crc32(stats.first(36)),stats.data()+36);
                emit bytesReceived(b+stats);
            }else if(streaming=="IQS"){
                // A constant-frequency tone 10 kHz above centre, sent as (I,-Q).
                const int samples=500;const double fs=16e6/decimation;
                QByteArray b(24+samples*2+4,0);b.replace(0,4,"IQS1");qToLittleEndian(sequence++,b.data()+4);qToLittleEndian(sampleIndex,b.data()+8);
                qToLittleEndian(quint16(samples),b.data()+16);b[18]=8;b[19]=0;qToLittleEndian(quint16(decimation),b.data()+20);b[22]=0;b[23]=7;
                for(int i=0;i<samples;++i){const double p=2*M_PI*10000*double(sampleIndex+i)/fs;b[24+2*i]=char(qint8(std::lround(60*std::cos(p))));b[25+2*i]=char(qint8(std::lround(-60*std::sin(p))));}
                sampleIndex+=samples;
                qToLittleEndian(crc32(b.first(b.size()-4)),b.data()+b.size()-4);
                emit bytesReceived(b);
            }
        });
    }
    void open(){emit portOpened();}
    void reply(const QByteArray&text){emit bytesReceived(text+'\n');}
    bool writeBytes(const QByteArray&data)override{
        // Any byte stops a running stream; the end record follows.
        if(!streaming.isEmpty()){
            const QByteArray end=streaming=="SPEC"?"SPECEND":"IQSEND";
            streaming.clear();timer.stop();++stops;
            QTimer::singleShot(0,this,[this,end]{reply(end+" 0 0 1 100 200 0 0 1 0 0 1 1");});
            return true;
        }
        for(const auto&raw:data.split('\n')){
            const QByteArray line=raw.trimmed();if(line.isEmpty())continue;
            commands.append(QString::fromLatin1(line));
            QTimer::singleShot(0,this,[this,line]{handle(line);});
        }
        return true;
    }
    void handle(const QByteArray&line){
        const auto f=line.split(' ');
        if(busy){reply("ERR busy");return;}
        if(f[0]=="SYNC")reply(line);
        else if(f[0]=="INFO")reply("S3SDR 6 burst 16380");
        else if(f[0]=="VERSION?")reply("VERSION {\"rev\":\"ctest\"}");
        else if(f[0]=="CAPS")reply("CAPS VERSION GPIO UARTBAUD RXLIMITS SERIALLEASE DUALSERIAL TUNEEXT RX40 RX16 LPFANA GAIN HWAGC IQ8 RING SPEC SPECN SPECCAPS SPECSTAT DCT");
        else if(f[0]=="LIMITS?")reply("LIMITS {\"gain\":[0,60,1],\"bandwidth\":[13,69,1,20],\"rates\":[80000000,40000000,16000000],\"bits\":[8,10]}");
        else if(f[0]=="RANGE?")reply("RANGE 100 6000 1");
        else if(f[0]=="GPIO?")reply("GPIO 3:Z 14:"+gpio14.toLatin1());
        else if(f[0]=="SPECINFO?")reply("SPECINFO {\"continuous\":true,\"transports\":[\"USB\"],\"profiles\":[[40000000,1,1024,1,1,1],[40000000,1,2048,1,1,1],[80000000,0,1024,1,1,1],[16000000,6,256,1,1,1]]}");
        else if(f[0]=="FOFS"){fofs=f.value(1).toInt();reply(std::abs(fofs)<=1000?"OK":"ERR args");}
        else if(f[0]=="FREQ"){frequency=f.value(1).toInt();reply("OK");}
        else if(f[0]=="GAIN"){gain=QString::fromLatin1(line.mid(5));reply("OK");}
        else if(f[0]=="BANDWIDTH"){bandwidth=f.value(1).toDouble();reply("OK");}
        else if(f[0]=="DC")reply("OK");
        else if(f[0]=="GPIO"&&f.size()==3){if(f[1]=="14"){gpio14=QString::fromLatin1(f[2]);reply("OK GPIO 14 "+f[2]);}else reply("ERR gpio_args");}
        else if(f[0]=="SPEC"){fft=f.value(6).toInt();rate=f.value(5)=="0"?80000000:f.value(5)=="6"?16000000:40000000;streaming="SPEC";sequence=0;
            reply("SPEC "+QByteArray::number(fft)+" "+QByteArray::number(rate)+" 12288 "+QByteArray::number(frequency));timer.start();}
        else if(f[0]=="IQS"){
            if(!supportsStream){reply("ERR transport");return;}
            decimation=f.value(2).toInt();streaming="IQS";sequence=0;sampleIndex=0;
            // As observed on an ESP32-S3: ring rate first, then decimation, bits, shift, mode, LO MHz.
            reply("IQS 16000000 "+f.value(2)+" 8 "+f.value(5,"7")+" "+f.value(6,"0")+" "+QByteArray::number(frequency));timer.start();}
        else if(f[0]=="CAP16"||f[0]=="CAP20"){
            const int samples=f.value(1).toInt();QByteArray iq((samples*(f[0]=="CAP20"?20:16)+7)/8,0);
            for(int i=0;i<iq.size();++i)iq[i]=char(i*7);
            reply("DATA "+QByteArray::number(samples)+" "+QByteArray::number(crc32(iq),16)+" 410");emit bytesReceived(iq);}
        else reply("ERR unknown");
    }
    void disconnectPort()override{streaming.clear();timer.stop();emit portClosing();}
    void setSdrMode(bool)override{}
};
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);app.setOrganizationName("QindaSDRTests");app.setApplicationName("EspSession");
    QTemporaryDir dir;qputenv("XDG_CONFIG_HOME",dir.path().toUtf8());
    int failures=0;auto check=[&](bool ok,const char*msg){if(!ok){++failures;std::fprintf(stderr,"FAIL: %s\n",msg);}};
    auto until=[&](auto condition,int ms){QElapsedTimer t;t.start();while(t.elapsed()<ms&&!condition()){QCoreApplication::processEvents();QThread::msleep(2);}return condition();};
    // Offline pieces first.
    {
        const auto limits=parseLimits("LIMITS {\"gain\":[0,60,2],\"bandwidth\":null,\"rates\":[16000000],\"bits\":[8]}");
        check(limits.valid&&limits.gainMax==60&&limits.gainStep==2&&!limits.hasBandwidth&&limits.rates.size()==1,"limits without a bandwidth mapping");
        check(!parseLimits("LIMITS nonsense").valid,"malformed limits rejected");
        const auto pins=parseGpio("GPIO 0:Z 3:0 14:1 99:x");
        check(pins.size()==3&&pins[2].toMap().value("pin").toInt()==14&&pins[2].toMap().value("state")=="1","GPIO list parsing ignores malformed entries");
        check(parseGpio("GPIO").isEmpty(),"empty GPIO list");
        // 10-bit packing: I=+5, -Q=-3, then I=-512, -Q=+511.
        auto pack=[](const QVector<int>&values){QByteArray out((values.size()*10+7)/8,0);for(int i=0;i<values.size();++i){const quint32 v=quint32(values[i])&0x3ff;for(int b=0;b<10;++b)if(v>>b&1)out[(i*10+b)/8]=char(quint8(out[(i*10+b)/8])|(1<<((i*10+b)%8)));}return out;};
        const auto unpacked=unpackCap20(pack({5,-3,-512,511}),2);
        check(unpacked==QVector<qint16>{5,-3,-512,511},"packed 10-bit samples unpack with sign");
        check(unpackCap20(QByteArray(2,0),2).isEmpty(),"short 10-bit payload rejected");
        Decoder d;d.feed("IQS 250000 64 8 7 2 2433\n");
        QByteArray f(24+8+4,0);f.replace(0,4,"IQS1");qToLittleEndian(quint32(7),f.data()+4);qToLittleEndian(quint16(4),f.data()+16);f[18]=8;f[19]=1;qToLittleEndian(quint16(64),f.data()+20);
        for(int i=0;i<8;++i)f[24+i]=char(i-4);
        qToLittleEndian(crc32(f.first(f.size()-4)),f.data()+f.size()-4);
        QVector<Event>events;for(char c:f)events+=d.feed(QByteArray(1,c));
        StreamFrame frame;
        check(events.size()==1&&events[0].kind==Event::IqStream&&streamFrame(events[0].data,frame)&&frame.sequence==7&&frame.samples==4&&frame.flags==1&&frame.iq8.size()==8&&qint8(frame.iq8[0])==-4,"stream frame survives bytewise fragmentation");
        auto bad=f;bad[26]^=1;events=d.feed(bad+f);
        check(d.crcErrors()==1&&events.size()==1,"corrupt stream frame excluded, next one recovered");
        events=d.feed("IQSEND 0 0 1 100 200 0 0 1 0 0 1 1\n");
        check(events.size()==1&&events[0].kind==Event::Line&&events[0].text.startsWith("IQSEND"),"stream end record returns to command mode");
        d.reset();d.expectIq(20);QByteArray packed(10,char(0x5a));
        events=d.feed("DATA 4 "+QByteArray::number(crc32(packed),16)+" 5\n"+packed);
        check(events.size()==1&&events[0].kind==Event::Iq&&events[0].samples==4&&events[0].data.size()==10,"10-bit capture length is five bytes per two samples");
    }
    FakeFirmware firmware;
    EspSpectrum esp(&firmware);
    esp.setStorageDirectory(dir.filePath("data"));
    int frames=0;double lastCentre=0,lastSpan=0;QVector<float>lastBins;
    QObject::connect(&esp,&EspSpectrum::spectrumFrame,&app,[&](const QVector<float>&bins,double centre,double span){++frames;lastBins=bins;lastCentre=centre;lastSpan=span;});
    firmware.open();
    check(until([&]{return esp.running()&&frames>=2;},5000),"session reaches a running spectrum");
    check(esp.family()=="S3SDR"&&esp.capabilities().contains("GPIO")&&esp.gainMax()==60&&esp.bandwidthAvailable()&&esp.bandwidthMax()==69,"capabilities and limits discovered");
    check(esp.rates().size()==3&&esp.fftSizes().size()==2&&esp.gpio().size()==2,"profiles and GPIO pins listed");
    check(esp.minFrequency()==1850&&esp.maxFrequency()==2750,"tuning limited to the measured reception range");
    check(lastBins.size()==1024&&lastSpan==40e6&&lastCentre==2437e6&&esp.coverage()==4.2,"spectrum frames carry centre, span and coverage");
    check(firmware.commands.contains("GAIN HARDWARE")&&firmware.commands.contains("DC 1")&&firmware.commands.contains("BANDWIDTH 0"),"default front-end settings sent");
    // Fine tuning: whole megahertz plus a kilohertz offset, applied while streaming.
    firmware.commands.clear();frames=0;
    esp.tune(2412.25);
    check(until([&]{return esp.running()&&frames>=2&&esp.frequency()==2412.25;},5000),"retune while streaming");
    check(firmware.commands.contains("FOFS 250")&&firmware.commands.contains("FREQ 2412")&&firmware.stops==1,"1 kHz tuning uses FOFS and a clean stop/start");
    esp.tune(5000);check(esp.frequency()==2412.25,"out-of-range tuning refused");
    firmware.commands.clear();
    esp.setManualGain(true);esp.setGainIndex(37);esp.setBandwidth(20);esp.setFftBins(2048);esp.setMaxDetector(true);esp.setSpectrumRate(40000000);
    check(until([&]{return esp.running()&&lastBins.size()==2048;},6000),"profile change takes effect");
    check(firmware.gain=="MANUAL 37"&&firmware.bandwidth==20&&firmware.commands.last().startsWith("SPEC 0 1 1 1 1 2048"),"manual gain, bandwidth and max detector sent");
    // GPIO needs the stream paused; it resumes afterwards.
    frames=0;esp.setGpio(14,"1");
    check(until([&]{return firmware.gpio14=="1"&&esp.running()&&frames>=1;},5000)&&esp.gpio()[1].toMap().value("state")=="1","GPIO set between captures, stream resumed");
    esp.setGpio(99,"1");esp.setGpio(14,"X");check(firmware.gpio14=="1","invalid GPIO requests are not sent");
    // Snapshots: 8-bit and packed 10-bit, each saved with metadata.
    esp.setCaptureSamples(4096);esp.setCaptureRateCode(6);esp.captureSnapshot();
    check(until([&]{return esp.savedCapture().endsWith(".esp-iq8");},5000)&&QFileInfo(esp.savedCapture()).size()==8192,"8-bit snapshot saved");
    QFile meta(esp.savedCapture()+".json");check(meta.open(QIODevice::ReadOnly),"snapshot metadata exists");
    const auto info=QJsonDocument::fromJson(meta.readAll()).object();
    check(info.value("sample_rate_hz").toDouble()==16e6&&info.value("crc_verified").toBool()&&info.value("center_frequency_hz").toDouble()==2412.25e6,"snapshot metadata records rate and tuned frequency");
    esp.setCaptureTenBit(true);esp.captureSnapshot();
    check(until([&]{return esp.savedCapture().endsWith(".esp-iq10");},5000)&&QFileInfo(esp.savedCapture()).size()==10240,"10-bit snapshot saved in its packed form");
    check(until([&]{return esp.running();},3000),"spectrum resumes after a snapshot");
    // Continuous narrowband I/Q with the offset local oscillator.
    firmware.commands.clear();frames=0;
    esp.setView("stream");
    check(until([&]{return esp.running()&&esp.view()=="stream"&&frames>=3;},8000),"continuous I/Q stream produces host-side spectra");
    check(firmware.commands.contains("FREQ 2408")&&firmware.fofs==250&&firmware.commands.last()=="IQS 0 64 8 6 7 2","LO parked 4 MHz below the wanted centre in mode 2");
    check(esp.sampleRate()==250000&&lastSpan==250000&&lastCentre==2412.25e6,"stream spectra are centred on the wanted frequency");
    int peak=0;for(int i=0;i<lastBins.size();++i)if(lastBins[i]>lastBins[peak])peak=i;
    check(std::abs((peak-lastBins.size()/2)*250000.0/lastBins.size()-10000)<600,"conjugated samples put the test tone above centre");
    esp.setDemod("nfm");esp.setListenBandwidth(25000);
    check(until([&]{return esp.listening()&&esp.signalDb()>-12;},4000),"stream channel is measured for listening");
    esp.setStreamDecimation(256);
    check(until([&]{return esp.running()&&esp.sampleRate()==62500;},6000)&&firmware.commands.last()=="IQS 0 256 8 6 7 2","decimation change restarts the stream");
    esp.startIqRecording(1);
    check(until([&]{return esp.recording().value("iqActive").toBool();},3000)&&until([&]{return !esp.recording().value("iqActive").toBool();},6000),"stream recording stops at its limit");
    QFile sigmf(esp.recording().value("iqPath").toString().replace(".sigmf-data",".sigmf-meta"));
    check(sigmf.open(QIODevice::ReadOnly)&&QJsonDocument::fromJson(sigmf.readAll()).object().value("global").toObject().value("core:datatype")=="ci8","stream recording is standard signed I/Q with SigMF metadata");
    esp.stop();check(until([&]{return !esp.running();},3000),"stream stops on request");
    // A connection without the stream reports that instead of failing the link.
    firmware.supportsStream=false;esp.start();
    check(until([&]{return esp.status().contains("does not provide the continuous I/Q stream");},4000)&&esp.available(),"missing stream support is explained, link kept");
    esp.setView("spectrum");esp.start();
    check(until([&]{return esp.running()&&esp.view()=="spectrum";},5000),"wideband spectrum still available");
    firmware.disconnectPort();check(!esp.available()&&!esp.running(),"disconnect ends the session");
    std::printf("ESP-SDR session verification: %s\n",failures?"FAILED":"passed");return failures?1:0;
}
