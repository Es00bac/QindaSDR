// SPDX-License-Identifier: LGPL-3.0-or-later
#include "packet_capture.h"
#include "dsp.h"
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>
#include <QDateTime>
#include <QDesktopServices>
#include <QUrl>
#include <QUuid>
#include <QSettings>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
PacketCapture::PacketCapture(Receiver*receiver,const QString&directory,QObject*parent):QObject(parent),m_receiver(receiver),m_directory(directory){
    const double saved=QSettings().value("capture/centerMHz",915.0).toDouble();
    if(valid(saved))m_frequency=saved;
    m_scan.setInterval(1000);connect(&m_scan,&QTimer::timeout,this,&PacketCapture::refresh);
    connect(receiver,&Receiver::iqChunk,this,&PacketCapture::ingest);
    connect(receiver,&Receiver::resetPlot,this,[this]{if(m_active)stopWithStatus("Capture stopped · receiver tuning changed");});
    // The receiver now retunes without restarting; a moved centre or sample rate still ends the session.
    connect(receiver,&Receiver::retuned,this,[this]{if(m_active)stopWithStatus("Capture stopped · receiver tuning changed");});
    connect(receiver,&Receiver::changed,this,[this]{if(m_active&&!m_receiver->running())stopWithStatus("Capture stopped · receiver is not running");});
    connect(&m_decoder,&QProcess::readyReadStandardOutput,this,&PacketCapture::decodedOutput);
    connect(&m_decoder,&QProcess::readyReadStandardError,this,[this]{m_diagnostic=(m_diagnostic+QString::fromUtf8(m_decoder.readAllStandardError())).right(12000);});
    connect(&m_decoder,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){if(!m_stopping&&e==QProcess::FailedToStart)stopWithStatus("Decoder could not start: "+m_decoder.errorString());});
    connect(&m_decoder,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this](int code,QProcess::ExitStatus){
        if(!m_stopping&&m_active)stopWithStatus(QString("Capture decoder exited (%1) · see details").arg(code));
    });
    refresh();
}
PacketCapture::~PacketCapture(){stop();}
bool PacketCapture::writeJson(const QString&path,const QJsonObject&object){
    QSaveFile file(path);if(!file.open(QIODevice::WriteOnly))return false;
    file.setPermissions(QFile::ReadOwner|QFile::WriteOwner);
    auto data=QJsonDocument(object).toJson();return file.write(data)==data.size()&&file.commit();
}
bool PacketCapture::valid(double mhz){return std::isfinite(mhz)&&mhz>=Receiver::minMHz+1.1&&mhz<=Receiver::maxMHz-1.1;}
void PacketCapture::setFrequency(double value){
    if(!valid(value)||value==m_frequency)return;
    const bool resume=m_active;if(resume)stop();m_frequency=value;
    QSettings().setValue("capture/centerMHz",value);if(resume)start();emit changed();
}
void PacketCapture::start(double frequency){
    if(frequency!=0&&!valid(frequency)){m_status="Choose a capture centre between 1.6 and 1764.9 MHz";emit changed();return;}
    if(frequency!=0)setFrequency(frequency);
    if(m_active)return;
    refresh();
    if(m_usedBytes>=budget){m_status="512 MiB capture budget reached · move saved files before restarting";emit changed();return;}
    const auto decoder=QStandardPaths::findExecutable("rtl_433");
    if(decoder.isEmpty()){m_status="rtl_433 is required · install the QindaSDR Portage update";emit changed();return;}
    m_session=m_directory+"/"+QDateTime::currentDateTimeUtc().toString("yyyyMMdd-THHmmss-zzz")+"-"+QString::number(m_frequency)+"MHz-"+QUuid::createUuid().toString(QUuid::Id128).left(6);
    if(!QDir().mkpath(m_session)){m_status="Cannot create capture directory";emit changed();return;}
    QFile::setPermissions(m_session,QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner);
    // The decoders and burst detector are built for exactly 2.048 MS/s.
    m_receiver->setSampleRate(Sdr::sampleRate);
    m_receiver->tune(m_frequency);
    const QJsonObject session{{"format","QindaSDR burst capture 1"},{"started_utc",QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
        {"center_frequency_hz",qRound64(m_frequency*1e6)},{"sample_rate_hz",Sdr::sampleRate},{"iq_format","cu8: unsigned interleaved I,Q"},
        {"gain_db",m_receiver->gain()},{"coverage_low_hz",qRound64(m_frequency*1e6-Sdr::sampleRate/2)},{"coverage_high_hz",qRound64(m_frequency*1e6+Sdr::sampleRate/2)},
        {"detectors","rtl_433 OOK/FSK plus 6 dB wideband energy bursts; candidates are not verified packets"}};
    if(!writeJson(m_session+"/session.json",session)){m_status="Cannot write capture metadata";emit changed();return;}
    m_jsonl.setFileName(m_session+"/decoded.jsonl");
    if(!m_jsonl.open(QIODevice::WriteOnly|QIODevice::Append)){m_status="Cannot open decoded packet log";emit changed();return;}
    m_jsonl.setPermissions(QFile::ReadOwner|QFile::WriteOwner);
    m_diagnostic.clear();m_stdout.clear();m_detector.reset();m_manual.clear();m_manualRemaining=0;m_sequence=0;
    m_decoder.setWorkingDirectory(m_session);
    // -c 0 prevents unrelated user configurations from creating network outputs.
    // One owned decoder reads the same I/Q stream as the waterfall; it never opens USB.
    const QString stream=QString("cu8:%1M:2048k:-").arg(m_frequency);
    m_decoder.start(decoder,{"-c","0","-r",stream,"-s","2048000","-f",QString::number(qRound64(m_frequency*1e6)),"-S","all","-F","json","-M","time:iso","-M","level","-M","protocol","-A"});
    m_active=true;m_scan.start();m_status=QString("Capturing %1 MHz · raw candidates + recognized packets").arg(m_frequency);emit changed();
}
void PacketCapture::stop(){stopWithStatus("Device capture stopped · saved files retained");}
void PacketCapture::stopWithStatus(const QString&text){
    if(m_stopping)return;
    m_stopping=true;m_active=false;m_scan.stop();
    if(m_decoder.state()!=QProcess::NotRunning){
        m_decoder.closeWriteChannel();
        if(!m_decoder.waitForFinished(1500)){m_decoder.terminate();if(!m_decoder.waitForFinished(500)){m_decoder.kill();m_decoder.waitForFinished(500);}}
    }
    decodedOutput();
    const auto partial=m_detector.finish();if(!partial.iq.isEmpty())saveBurst(partial,"Wideband energy burst (stopped early)");
    if(!m_manual.isEmpty()){saveBurst({m_manual,0,true},"Manual capture (stopped early)");m_manual.clear();}
    m_manualRemaining=0;m_jsonl.close();m_detector.reset();refresh();m_status=text;m_stopping=false;emit changed();
}
void PacketCapture::ingest(const QByteArray&iq){
    if(!m_active)return;
    if(m_decoder.bytesToWrite()>8*1024*1024){stopWithStatus("Capture paused · decoder cannot keep up; no silent sample drops");return;}
    if(m_decoder.write(iq)<0){stopWithStatus("Capture stopped · decoder input failed");return;}
    if(m_manualRemaining>0){
        const auto take=std::min(m_manualRemaining,int(iq.size()));m_manual.append(iq.constData(),take);m_manualRemaining-=take;
        if(m_manualRemaining==0){saveBurst({m_manual,0,false},"Manual 2-second I/Q");m_manual.clear();}
    }
    for(const auto&burst:m_detector.feed(iq)){saveBurst(burst,"Wideband energy burst (unclassified)");if(!m_active)break;}
}
void PacketCapture::saveBurst(const RadioBurst&burst,const QString&detector){
    if(burst.iq.isEmpty()||m_session.isEmpty())return;
    if(m_usedBytes+burst.iq.size()>budget){if(m_active)stopWithStatus("512 MiB capture budget reached · files retained");return;}
    const QString filename=QString("iq-%1_%2M_2048k.cu8").arg(++m_sequence,5,10,QChar('0')).arg(m_frequency);
    const auto path=m_session+"/"+filename;QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly)){if(m_active)stopWithStatus("Capture stopped · unable to save I/Q");return;}
    file.setPermissions(QFile::ReadOwner|QFile::WriteOwner);
    if(file.write(burst.iq)!=burst.iq.size()||!file.commit()){if(m_active)stopWithStatus("Capture stopped · I/Q write failed");return;}
    m_usedBytes+=burst.iq.size();
    const bool metadataSaved=writeJson(path+".json",{{"detector",detector},{"saved_utc",QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
        {"center_frequency_hz",qRound64(m_frequency*1e6)},{"sample_rate_hz",Sdr::sampleRate},{"format","cu8"},
        {"samples",burst.iq.size()/2},{"above_noise_db",burst.aboveNoiseDb},{"truncated",burst.truncated},{"verified_packet",false}});
    if(!metadataSaved&&m_active)stopWithStatus("Capture stopped · unable to save metadata");
}
void PacketCapture::captureNow(){
    if(!m_active||m_manualRemaining>0)return;
    m_manual.clear();m_manualRemaining=int(Sdr::sampleRate*2*2);m_status="Recording 2 seconds of raw I/Q…";emit changed();
}
void PacketCapture::decodedOutput(){
    if(m_decoder.isOpen())m_stdout.append(m_decoder.readAllStandardOutput());
    if(m_stdout.size()>1024*1024){m_stdout.clear();return;}
    int newline;
    while((newline=m_stdout.indexOf('\n'))>=0){
        const auto line=m_stdout.left(newline);m_stdout.remove(0,newline+1);
        auto doc=QJsonDocument::fromJson(line);if(!doc.isObject())continue;
        auto object=doc.object();object.insert("capture_received_utc",QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));object.insert("capture_frequency_hz",qRound64(m_frequency*1e6));
        const auto json=QJsonDocument(object).toJson(QJsonDocument::Compact)+'\n';
        if(m_jsonl.isOpen()&&(m_jsonl.write(json)!=json.size()||!m_jsonl.flush())){stopWithStatus("Capture stopped · decoded log write failed");return;}
        ++m_decodedCount;m_packets.prepend(QVariantMap{{"time",object.value("capture_received_utc").toString()},
            {"model",object.value("model").toString("Decoded message")},{"frequency",m_frequency},{"json",QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Indented))}});
        if(m_packets.size()>200)m_packets.removeLast();
        emit changed();
    }
}
void PacketCapture::refresh(){
    QList<QFileInfo>files;m_usedBytes=0;
    QDirIterator it(m_directory,QDir::Files,QDirIterator::Subdirectories);
    while(it.hasNext()){
        it.next();const auto file=it.fileInfo();if(file.isSymLink())continue;m_usedBytes+=file.size();
        if(file.suffix()=="cu8")files.append(file);
    }
    std::sort(files.begin(),files.end(),[](const auto&a,const auto&b){return a.lastModified()>b.lastModified();});
    m_captures.clear();
    m_captureCount=files.size();
    for(const auto&file:files){
        if(m_captures.size()>=200)break;
        QString detector=file.fileName().startsWith("g")?"OOK / FSK candidate":"Energy / manual I/Q";
        const auto match=QRegularExpression("_([0-9]+(?:\\.[0-9]+)?)M_").match(file.fileName());
        double frequency=match.hasMatch()?match.captured(1).toDouble():0;
        QFile session(file.absolutePath()+"/session.json");
        if(session.open(QIODevice::ReadOnly)){
            const auto hz=QJsonDocument::fromJson(session.read(65536)).object().value("center_frequency_hz").toDouble();
            if(hz>0)frequency=hz/1e6;
        }
        m_captures.append(QVariantMap{{"file",file.fileName()},{"path",file.absoluteFilePath()},{"time",file.lastModified().toUTC().toString(Qt::ISODateWithMs)},
            {"bytes",file.size()},{"duration",file.size()/(2*Sdr::sampleRate)},{"detector",detector},{"frequency",frequency}});
        if(!QFile::exists(file.absoluteFilePath()+".json")&&file.lastModified().msecsTo(QDateTime::currentDateTime())>1500){
            writeJson(file.absoluteFilePath()+".json",{{"detector",detector},{"saved_utc",file.lastModified().toUTC().toString(Qt::ISODateWithMs)},
                {"center_frequency_hz",qRound64(frequency*1e6)},{"sample_rate_hz",Sdr::sampleRate},{"format","cu8"},{"samples",file.size()/2},{"verified_packet",false}});
        }
    }
    if(m_active&&m_usedBytes>=budget-16*1024*1024){stopWithStatus("Capture budget reached · about 512 MiB saved; files retained");return;}
    if(m_active&&m_manualRemaining==0)m_status=QString("Capturing %1 MHz · raw candidates + recognized packets").arg(m_frequency);
    emit changed();
}
void PacketCapture::openDirectory(){QDir().mkpath(m_directory);QDesktopServices::openUrl(QUrl::fromLocalFile(m_directory));}
