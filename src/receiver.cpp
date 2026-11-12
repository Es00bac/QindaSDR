// SPDX-License-Identifier: LGPL-3.0-or-later
#include "receiver.h"
#include "dsp.h"
#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QSettings>
#include <algorithm>
#include <cmath>
Receiver::Receiver(QObject *parent):QObject(parent) {
    QSettings settings;
    m_mode=settings.value("mode","sky").toString()=="spectrum"?"spectrum":"sky";
    m_frequency=settings.value("frequency",99.5).toDouble();
    m_gain=settings.value("gain",49.6).toDouble();
    if(!std::isfinite(m_frequency)||m_frequency<24||m_frequency>1766)m_frequency=99.5;
    if(!std::isfinite(m_gain)||m_gain<0||m_gain>49.6)m_gain=49.6;
    m_poll.setInterval(1000); m_fft.setInterval(80);
    connect(&m_poll,&QTimer::timeout,this,&Receiver::readAircraft);
    connect(&m_fft,&QTimer::timeout,this,&Receiver::readSpectrum);
    connect(&m_process,&QProcess::readyReadStandardOutput,this,[this]{
        auto bytes=m_process.readAllStandardOutput();
        if (m_mode!="spectrum") return;
        emit iqChunk(bytes);
        m_iq.append(bytes);
        // Preserve interleaved I/Q alignment when shedding old samples.
        if (m_iq.size()>524288) m_iq.remove(0,((m_iq.size()-262144)/2)*2);
        m_lastSamples=QDateTime::currentMSecsSinceEpoch();
    });
    connect(&m_process,&QProcess::readyReadStandardError,this,[this]{
        m_diagnostic.append(QString::fromUtf8(m_process.readAllStandardError()));
        m_diagnostic=m_diagnostic.right(6000);
        emit changed();
    });
    connect(&m_process,&QProcess::errorOccurred,this,[this](QProcess::ProcessError error){
        if (m_stopping || error==QProcess::Crashed) return;
        m_status="Receiver error: "+m_process.errorString();
        m_running=false; m_poll.stop(); m_fft.stop(); emit changed();
    });
    connect(&m_process,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,
        [this](int code,QProcess::ExitStatus){
            if (m_stopping) return;
            m_running=false; m_poll.stop(); m_fft.stop();
            m_status=QString("Receiver stopped (exit %1). See receiver details.").arg(code);
            m_rate=0; emit changed();
        });
}
Receiver::~Receiver(){stop();}
void Receiver::stop() {
    m_stopping=true; m_poll.stop(); m_fft.stop();
    if (m_process.state()!=QProcess::NotRunning) {
        m_process.terminate();
        if (!m_process.waitForFinished(1500)) {m_process.kill();m_process.waitForFinished(1000);}
    }
    m_running=false; m_stopping=false; m_rate=0; m_iq.clear();
    m_status="Stopped · display frozen"; emit changed();
}
void Receiver::sky(bool receive){stop();m_mode="sky";if(receive)start();else emit changed();}
void Receiver::tune(double mhz, bool receive) {
    if (!std::isfinite(mhz)||mhz<24||mhz>1766) {
        m_status="Choose a frequency between 24 and 1766 MHz";emit changed();return;
    }
    stop();m_mode="spectrum";m_frequency=mhz;if(receive)start();else emit changed();
}
void Receiver::setGain(double gain) {
    if (!std::isfinite(gain)||gain<0||gain>49.6) return;
    const bool restart=m_running; stop();m_gain=gain;
    if(restart) start(); else emit changed();
}
void Receiver::start() {
    if(m_running) return;
    const auto command=QStandardPaths::findExecutable(m_mode=="sky"?"dump1090":"rtl_sdr");
    if(command.isEmpty()) {m_status="Missing receiver program. Install qindasdr through Portage.";emit changed();return;}
    QSettings settings;
    settings.setValue("mode",m_mode);settings.setValue("frequency",m_frequency);settings.setValue("gain",m_gain);
    m_diagnostic.clear();m_iq.clear();m_peakPower=-120;m_peakFrequency=0;
    QStringList args;
    if(m_mode=="sky") {
        if(!m_json.isValid()){m_status="Cannot create receiver data directory";emit changed();return;}
        QFile::remove(m_json.filePath("aircraft.json"));
        m_store=AircraftStore{};m_seen.clear();m_selected.clear();m_lastJsonTime=0;m_lastMessages=0;
        args={"--device-type","rtlsdr","--gain",QString::number(m_gain),
            "--write-json",m_json.path(),"--write-json-every","1","--quiet","--no-fix"};
    } else {
        args={"-f",QString::number(qRound64(m_frequency*1e6)),"-s","2048000",
            "-g",QString::number(m_gain),"-"};
    }
    m_status=m_mode=="sky"?"Listening on 1090 MHz · waiting for aircraft":"Opening receiver…";
    m_lastSamples=QDateTime::currentMSecsSinceEpoch();
    m_running=true;emit resetPlot();emit changed();
    m_process.start(command,args);
    if(m_mode=="sky") m_poll.start();else m_fft.start();
}
void Receiver::readAircraft() {
    QFile file(m_json.filePath("aircraft.json"));
    if(!file.open(QIODevice::ReadOnly)) return;
    const auto document=QJsonDocument::fromJson(file.read(2*1024*1024));
    if(!document.isObject()) return;
    const auto o=document.object();
    const double now=o.value("now").toDouble();
    if(QDateTime::currentSecsSinceEpoch()-now>5) {
        m_status="No fresh decoder data · last positions hidden";
        m_store=AircraftStore{};m_rate=0;emit changed();return;
    }
    if(now<=m_lastJsonTime) return;
    m_store.ingest(o);
    if(m_lastJsonTime>0) m_rate=std::max(0.0,double(m_store.messages-m_lastMessages)/(now-m_lastJsonTime));
    m_lastMessages=m_store.messages;m_lastJsonTime=now;
    for(const auto&a:m_store.aircraft()) m_seen.insert(a.hex);
    if(!m_store.aircraft().contains(m_selected)) {
        auto rows=m_store.rows();
        m_selected=rows.isEmpty()?QString{}:rows.first().toMap().value("hex").toString();
    }
    m_status=m_store.aircraft().isEmpty()?"Listening on 1090 MHz · waiting for aircraft"
        :"Live aircraft broadcasts · 1090 MHz";
    emit changed();
}
void Receiver::readSpectrum() {
    if(m_iq.size()<Sdr::fftSize*2) {
        if(QDateTime::currentMSecsSinceEpoch()-m_lastSamples>5000) {
            m_status="Waiting for radio samples · check receiver details";emit changed();
        }
        return;
    }
    const int bytes=std::min(int(m_iq.size()/2)*2,16*Sdr::fftSize*2);
    // Keep a possible trailing partial I/Q pair for the next read.
    const int end=(m_iq.size()/2)*2;
    auto bins=Sdr::spectrum(m_iq.mid(end-bytes,bytes));m_iq.remove(0,end);
    if(bins.isEmpty()) return;
    // Ignore DC-removal notch and outer 5% when reporting a peak.
    int peak=100;
    for(int i=100;i<bins.size()-100;++i)
        if(std::abs(i-Sdr::fftSize/2)>5 && bins[i]>bins[peak]) peak=i;
    m_peakPower=bins[peak];
    m_peakFrequency=m_frequency+(peak-Sdr::fftSize/2)*Sdr::sampleRate/Sdr::fftSize/1e6;
    m_status="Live I/Q · 2.048 million samples / second";
    emit spectrumFrame(bins);emit changed();
}
void Receiver::setSelected(const QString &hex){m_selected=hex;emit changed();}
QVariantMap Receiver::selectedAircraft()const {
    return m_store.aircraft().contains(m_selected)?m_store.aircraft().value(m_selected).toMap():QVariantMap{};
}
