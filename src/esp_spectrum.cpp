// SPDX-License-Identifier: LGPL-3.0-or-later
#include "esp_spectrum.h"
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QDir>
#include <QDirIterator>
#include <QSaveFile>
#include <QDesktopServices>
#include <QUuid>
#include <QtEndian>
#include <cmath>
#include <algorithm>
namespace {qint64 now(){return QDateTime::currentMSecsSinceEpoch();}
QString folder(){return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)+"/esp-captures";}}
EspSpectrum::EspSpectrum(SerialReceiver*serial,QObject*parent):QObject(parent),m_serial(serial){
    m_frequency=m_desiredFrequency=std::clamp(QSettings().value("espSdr/frequency",2437).toDouble(),1850.0,2700.0);
    connect(serial,&SerialReceiver::portOpened,this,&EspSpectrum::opened);
    connect(serial,&SerialReceiver::bytesReceived,this,&EspSpectrum::receive);
    connect(serial,&SerialReceiver::portClosing,this,[this]{if(m_running)m_serial->writeBytes("\n");m_running=m_available=false;m_phase="disconnected";m_status="ESP-SDR disconnected";m_timer.stop();emit changed();});
    m_timer.setInterval(100);
    connect(&m_timer,&QTimer::timeout,this,[this]{
        if(m_dirty){m_dirty=false;emit spectrumFrame(m_bins);emit changed();}
        if(m_running&&now()-m_lastFrame>5000){fail("ESP-SDR stream stalled; reconnect the board");return;}
        if(!m_deadline||now()<=m_deadline)return;
        if(m_phase=="sync"&&!m_available){
            if(++m_attempts<3)command("sync",("SYNC "+m_nonce).toLatin1());
            else{m_phase="idle";m_deadline=0;m_status="No ESP-SDR reply · Remote ID firmware may be installed";emit changed();}
        }else fail("ESP-SDR command timed out · reconnect to reestablish the stream boundary");
    });
}
EspSpectrum::~EspSpectrum(){if(m_running)m_serial->writeBytes("\n");}
void EspSpectrum::opened(){
    m_decoder.reset();m_available=m_running=false;m_wanted=true;m_attempts=0;m_frames=m_lost=0;m_coverage=-1;m_bins.clear();m_firmware.clear();m_haveSequence=false;
    m_nonce=QString::number(now());m_status="Identifying ESP32 firmware";
    m_phase="booting";m_deadline=0;m_timer.start();m_serial->writeBytes("\n");
    const auto nonce=m_nonce;
    QTimer::singleShot(250,this,[this,nonce]{if(m_phase=="booting"&&m_nonce==nonce){m_decoder.reset();command("sync",("SYNC "+m_nonce).toLatin1());}});
    emit resetPlot();emit changed();
}
void EspSpectrum::command(const QString&phase,const QByteArray&cmd){
    m_phase=phase;m_deadline=now()+3000;
    if(!m_serial->writeBytes(cmd+'\n'))fail("Cannot send ESP-SDR command");
}
void EspSpectrum::fail(const QString&message){
    m_serial->disconnectPort();m_status=message;m_phase="failed";m_deadline=0;m_timer.stop();emit changed();
}
void EspSpectrum::receive(const QByteArray&data){
    if(m_phase=="disconnected"||m_phase=="failed"||m_phase=="remote-id"||m_phase=="booting")return;
    for(const auto&e:m_decoder.feed(data)){
        if(e.kind==EspProtocol::Event::Error){fail(e.text);break;}
        if(e.kind==EspProtocol::Event::Line){line(e.text);continue;}
        if(e.kind==EspProtocol::Event::Iq){save(e);continue;}
        if(e.kind==EspProtocol::Event::Stats){m_coverage=qFromLittleEndian<quint16>(e.data.constData()+8)/10.0;m_dirty=true;continue;}
        if(e.kind==EspProtocol::Event::Spectrum){
            if(!m_running&&m_phase!="stopping")continue;
            const auto seq=qFromLittleEndian<quint32>(e.data.constData()+4);
            if(m_haveSequence&&seq>m_sequence+1)m_lost+=seq-m_sequence-1;
            m_haveSequence=true;m_sequence=seq;++m_frames;m_lastFrame=now();m_bins=EspProtocol::spectrum(e.data);
            const auto flags=quint8(e.data[22]);
            m_status=(flags&8)?"Live spectrum snapshots · reception has gaps":"Live on-chip spectrum · only a fraction of samples is analyzed";
            m_peak=-100;for(int i=0;i<m_bins.size();++i)if(std::abs(i-m_bins.size()/2)>2&&i>8&&i<m_bins.size()-8)m_peak=std::max(m_peak,m_bins[i]);
            m_dirty=true;
        }
    }
}
void EspSpectrum::line(const QString&text){
    if(text.startsWith('{')&&!m_available){
        auto o=QJsonDocument::fromJson(text.toUtf8()).object();
        if(o.value("type")=="status"&&o.value("msg").toString().contains("scanning",Qt::CaseInsensitive)){
            m_phase="remote-id";m_deadline=0;m_status="Remote ID firmware connected · raw I/Q requires ESP-SDR firmware";emit changed();
        }return;
    }
    if(text.startsWith("ERR ")){if(m_phase!="sync")fail("ESP-SDR: "+text);return;}
    if(m_phase=="sync"&&text=="SYNC "+m_nonce){command("info","INFO");return;}
    if(m_phase=="info"){
        const auto match=QRegularExpression("^S3SDR ([0-9]+) burst ([0-9]+)$").match(text);
        if(!match.hasMatch())return;
        if(match.captured(1).toInt()<6||match.captured(2).toInt()<16380){fail("ESP-SDR firmware protocol is too old for this client");return;}
        m_available=true;m_serial->setSdrMode(true);command("version","VERSION?");emit changed();return;
    }
    if(m_phase=="version"&&text.startsWith("VERSION ")){m_firmware=text.mid(8);command("caps","CAPS");return;}
    if(m_phase=="caps"&&text.startsWith("CAPS ")){m_stats=text.split(' ').contains("SPECSTAT");command("profiles","SPECINFO?");return;}
    if(m_phase=="profiles"&&text.startsWith("SPECINFO ")){
        const auto info=QJsonDocument::fromJson(text.mid(9).toUtf8()).object();bool found=false;
        for(const auto&v:info.value("profiles").toArray()){
            const auto p=v.toArray();if(p.size()<5||p[0].toInt()!=40000000||p[2].toInt()!=1024)continue;
            m_rate=p[0].toInt();m_code=p[1].toInt();m_fft=p[2].toInt();m_stride=p[3].toInt();m_units=p[4].toInt();m_continuous=p.size()>5?p[5].toBool()||p[5].toInt()!=0:info.value("continuous").toBool();found=true;break;
        }
        if(!found){fail("A native USB 40 MS/s spectrum profile is required");return;}
        configure();return;
    }
    if(m_phase=="tune"&&text=="OK"){command("gain","GAIN HARDWARE");return;}
    if(m_phase=="gain"&&(text=="OK"||text.startsWith("GAIN "))){command("dc","DC 1");return;}
    if(m_phase=="dc"&&(text=="OK"||text.startsWith("DC "))){m_deadline=0;if(m_wanted)beginSpectrum();else{m_phase="idle";m_status="ESP-SDR ready · spectrum stopped";emit changed();}return;}
    if(m_phase=="starting"&&text.startsWith("SPEC ")){
        const auto fields=text.split(' ');if(fields.size()!=5||fields[1].toInt()!=m_fft||fields[2].toInt()!=int(m_rate)){fail("Unexpected ESP-SDR spectrum header");return;}
        m_running=true;m_haveSequence=false;m_lastFrame=now();m_deadline=0;m_phase="stream";m_status="Receiving raw-radio spectrum over USB";emit changed();return;
    }
    if(text.startsWith("SPECEND ")){
        const auto fields=text.split(' ');m_running=false;m_deadline=0;
        const auto next=m_next;m_next.clear();m_phase="idle";
        if(fields.value(1)!="0"){m_wanted=false;m_status="ESP-SDR capture stopped: "+text;emit changed();return;}
        if(next=="capture"){capture();return;}
        if(next=="tune"){configure();return;}
        m_status="ESP-SDR spectrum stopped";emit changed();
    }
}
void EspSpectrum::configure(){
    m_frequency=m_desiredFrequency;m_bins.clear();m_coverage=-1;emit resetPlot();emit changed();
    QSettings().setValue("espSdr/frequency",m_frequency);
    command("tune",("FREQ "+QString::number(int(m_frequency))).toLatin1());
}
void EspSpectrum::beginSpectrum(){command("starting",QString("SPEC 0 %1 %2 0 %3 %4%5").arg(m_stride).arg(m_units).arg(m_code).arg(m_fft).arg(m_stats?" 1":"").toLatin1());}
void EspSpectrum::requestStop(const QString&next){m_next=next;m_phase="stopping";m_deadline=now()+4000;if(!m_serial->writeBytes("\n"))fail("Unable to stop ESP-SDR stream");}
void EspSpectrum::start(){m_wanted=true;if(m_available&&m_phase=="idle")configure();}
void EspSpectrum::stop(){m_wanted=false;if(m_running&&m_phase=="stream")requestStop({});}
void EspSpectrum::tune(double mhz){
    if(!std::isfinite(mhz)||mhz<1850||mhz>2700)return;
    m_desiredFrequency=std::round(mhz);
    if(m_available&&m_phase=="stream")requestStop("tune");else if(m_available&&m_phase=="idle")configure();
}
void EspSpectrum::captureSnapshot(){if(!m_available)return;if(m_phase=="stream")requestStop("capture");else if(m_phase=="idle")capture();}
void EspSpectrum::capture(){m_decoder.expectIq();command("iq",QString("CAP16 16380 %1").arg(m_code).toLatin1());}
void EspSpectrum::save(const EspProtocol::Event&e){
    m_deadline=0;m_phase="idle";QDir().mkpath(folder());quint64 bytes=0;QDirIterator it(folder(),QDir::Files,QDirIterator::Subdirectories);while(it.hasNext()){it.next();bytes+=it.fileInfo().size();}
    if(bytes+quint64(e.data.size())>64*1024*1024){m_status="ESP32 capture storage reached 64 MiB · move saved files to free space";m_wanted=false;emit changed();return;}
    const auto timestamp=QDateTime::currentDateTimeUtc();const QString path=folder()+"/"+timestamp.toString("yyyyMMdd-HHmmss-zzz")+"-"+QString::number(int(m_frequency))+"MHz.esp-iq8";
    QJsonObject info{{"format","interleaved signed 8-bit I,-Q (negate Q for standard IQ)"},{"center_frequency_hz",m_frequency*1e6},{"sample_rate_hz",m_rate},{"samples",e.samples},{"capture_us",e.captureUs},{"received_utc",timestamp.toString(Qt::ISODateWithMs)},{"crc32",QString::number(EspProtocol::crc32(e.data),16)},{"crc_verified",true},{"firmware",m_firmware},{"reception","One short snapshot; not continuous recording"}};
    auto write=[](const QString&name,const QByteArray&data){QSaveFile f(name);if(!f.open(QIODevice::WriteOnly))return false;f.setPermissions(QFile::ReadOwner|QFile::WriteOwner);return f.write(data)==data.size()&&f.commit();};
    if(!write(path,e.data)||!write(path+".json",QJsonDocument(info).toJson())){m_wanted=false;m_status="Could not save ESP32 I/Q capture and metadata";emit changed();return;}
    m_saved=path;emit changed();if(m_wanted)beginSpectrum();else{m_status="Saved verified I/Q snapshot";emit changed();}
}
void EspSpectrum::openCaptures(){QDir().mkpath(folder());QDesktopServices::openUrl(QUrl::fromLocalFile(folder()));}
