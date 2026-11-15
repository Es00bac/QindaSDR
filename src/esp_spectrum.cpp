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
#include <QUrl>
#include <QtEndian>
#include <cmath>
#include <cstdio>
#include <algorithm>
namespace {
qint64 now(){return QDateTime::currentMSecsSinceEpoch();}
double rateForCode(int code){
    static const double rates[]={80e6,40e6,20e6,10e6,8e6,4e6,16e6,32e6,10666667,6.4e6};
    return code>=0&&code<10?rates[code]:0;
}
}
EspSpectrum::EspSpectrum(EspLink*link,QObject*parent,AudioRing*audio):QObject(parent),m_serial(link){
    QSettings s;
    m_frequency=m_desiredFrequency=std::clamp(s.value("espSdr/frequency",2437).toDouble(),100.0,6000.0);
    m_view=s.value("espSdr/view","spectrum").toString()=="stream"?"stream":"spectrum";
    m_wantRate=s.value("espSdr/rate",40000000).toInt();m_wantFft=s.value("espSdr/fft",1024).toInt();
    m_maxDetector=s.value("espSdr/maxDetector",false).toBool();m_dcTracking=s.value("espSdr/dcTracking",true).toBool();
    m_manualGain=s.value("espSdr/manualGain",false).toBool();m_gainIndex=s.value("espSdr/gainIndex",0).toInt();
    m_bandwidth=std::max(0.0,s.value("espSdr/bandwidth",0).toDouble());
    m_decimation=s.value("espSdr/decimation",64).toInt();if(m_decimation<64||m_decimation>1024||(m_decimation&(m_decimation-1)))m_decimation=64;
    m_offsetLo=s.value("espSdr/offsetLo",true).toBool();
    m_captureCode=s.value("espSdr/captureCode",1).toInt();if(m_captureCode!=0&&m_captureCode!=1&&m_captureCode!=6)m_captureCode=1;
    m_captureTenBit=s.value("espSdr/captureTenBit",false).toBool();
    m_config.fftSize=1024;m_config.frameRate=20;
    m_config.demod.mode=Sdr::modeFromName(s.value("espSdr/demod","off").toString());
    m_config.demod.bandwidthHz=s.value("espSdr/listenBandwidth",Sdr::defaultBandwidth(m_config.demod.mode)).toDouble();
    m_config.volume=std::clamp(s.value("espSdr/volume",0.6).toDouble(),0.0,1.5);
    m_config.squelchMode=s.value("espSdr/squelch",false).toBool()?1:0;
    m_engine=new RadioEngine(audio);
    m_engine->moveToThread(&m_thread);
    connect(&m_thread,&QThread::finished,m_engine,&QObject::deleteLater);
    connect(m_engine,&RadioEngine::spectrum,this,[this](const QVector<float>&bins,double centre,double rate){
        if(m_view!="stream"||!m_running)return;
        m_peak=-200;for(int i=4;i<bins.size()-4;++i)if(std::abs(i-bins.size()/2)>2)m_peak=std::max<double>(m_peak,bins[i]);
        emit spectrumFrame(bins,centre,rate);
    });
    connect(m_engine,&RadioEngine::levels,this,[this](const QVariantMap&values){m_levels=values;emit levelsChanged();});
    connect(m_engine,&RadioEngine::recording,this,[this](const QVariantMap&state){m_recording=state;emit recordingChanged();});
    m_thread.setObjectName("esp-dsp");
    m_thread.start();
    pushConfig();
    connect(link,&EspLink::portOpened,this,&EspSpectrum::opened);
    connect(link,&EspLink::bytesReceived,this,&EspSpectrum::receive);
    connect(link,&EspLink::portClosing,this,[this]{if(m_running)m_serial->writeBytes("\n");m_running=m_available=false;m_phase="disconnected";m_status="ESP-SDR disconnected";m_timer.stop();emit changed();});
    m_timer.setInterval(100);
    connect(&m_timer,&QTimer::timeout,this,[this]{
        if(m_dirty){
            m_dirty=false;
            QVector<float>bins(m_bins.size());for(int i=0;i<m_bins.size();++i)bins[i]=float(m_bins[i]);
            emit spectrumFrame(bins,m_frequency*1e6,m_rate);emit changed();
        }
        if(m_running&&now()-m_lastFrame>5000){fail("ESP-SDR stream stalled; reconnect the board");return;}
        if(!m_deadline||now()<=m_deadline)return;
        if(m_phase=="sync"&&!m_available){
            if(++m_attempts<6)command("sync",("SYNC "+m_nonce).toLatin1());
            else{m_phase="idle";m_deadline=0;m_status="No ESP-SDR reply · Remote ID firmware may be installed";emit changed();}
        }else fail("ESP-SDR command timed out · reconnect to reestablish the stream boundary");
    });
}
EspSpectrum::~EspSpectrum(){
    if(m_running)m_serial->writeBytes("\n");
    m_thread.quit();m_thread.wait(3000);
}
QVariantList EspSpectrum::rates()const{
    QList<int>seen;
    for(const auto&p:m_profiles)if(!seen.contains(p.rate))seen.append(p.rate);
    std::sort(seen.begin(),seen.end());
    QVariantList out;
    for(int rate:seen)out.append(QVariantMap{{"label",QString("%1 MS/s · %2 MHz span").arg(rate/1e6,0,'g',4).arg(rate/1e6,0,'g',4)},{"value",rate}});
    return out;
}
QVariantList EspSpectrum::fftSizes()const{
    QList<int>seen;
    for(const auto&p:m_profiles)if(p.rate==m_wantRate&&!seen.contains(p.fft))seen.append(p.fft);
    std::sort(seen.begin(),seen.end());
    QVariantList out;
    for(int fft:seen)out.append(QVariantMap{{"label",QString("%1 bins · %2 kHz each").arg(fft).arg(m_wantRate/1e3/fft,0,'f',1)},{"value",fft}});
    return out;
}
QVariantList EspSpectrum::streamRates()const{
    QVariantList out;
    for(int d:{64,128,256,512,1024})out.append(QVariantMap{{"label",QString("%1 kS/s").arg(16000.0/d,0,'g',4)},{"value",d}});
    return out;
}
QVariantList EspSpectrum::channels()const{
    // The three non-overlapping 20 MHz Wi-Fi channels used in North America,
    // and the three Bluetooth Low Energy advertising channels.
    QVariantList out;
    for(int ch:{1,6,11}){const double c=2412+5*(ch-1);out.append(QVariantMap{{"lowMhz",c-10},{"highMhz",c+10},{"label",QString("Wi-Fi %1").arg(ch)},{"row",0}});}
    const int ble[3][2]={{37,2402},{38,2426},{39,2480}};
    for(const auto&b:ble)out.append(QVariantMap{{"lowMhz",b[1]-1.0},{"highMhz",b[1]+1.0},{"label",QString("BLE %1").arg(b[0])},{"row",1}});
    return out;
}
const EspSpectrum::Profile*EspSpectrum::chosenProfile()const{
    const Profile*best=nullptr;
    for(const auto&p:m_profiles){
        if(p.rate==m_wantRate&&p.fft==m_wantFft)return &p;
        if(!best||(p.rate==m_wantRate&&best->rate!=m_wantRate)||(p.rate==best->rate&&std::abs(p.fft-m_wantFft)<std::abs(best->fft-m_wantFft)))best=&p;
    }
    return best;
}
void EspSpectrum::pushConfig(){
    EngineConfig config=m_config;
    config.demod.offsetHz=0;
    QMetaObject::invokeMethod(m_engine,[engine=m_engine,config]{engine->setConfig(config);},Qt::QueuedConnection);
}
void EspSpectrum::opened(){
    m_decoder.reset();m_available=m_running=false;m_wanted=true;m_attempts=0;m_frames=m_lost=0;m_coverage=-1;m_bins.clear();m_firmware.clear();m_haveSequence=false;
    m_capturePending=m_reconfigurePending=false;m_caps.clear();m_gpio.clear();m_profiles.clear();m_limits=EspProtocol::Limits{};m_steps.clear();m_queries.clear();m_oneshots.clear();m_activity.clear();m_busy.clear();m_fofs=0;
    m_nonce=QString::number(now());m_status="Identifying ESP32 firmware";
    m_phase="booting";m_deadline=0;m_timer.start();m_serial->writeBytes("\n");
    const auto nonce=m_nonce;
    QTimer::singleShot(250,this,[this,nonce]{if(m_phase=="booting"&&m_nonce==nonce){m_decoder.reset();command("sync",("SYNC "+m_nonce).toLatin1());}});
    emit resetPlot();emit changed();
}
void EspSpectrum::command(const QString&phase,const QByteArray&cmd){
    if(qEnvironmentVariableIsSet("QINDASDR_ESP_TRACE"))std::fprintf(stderr,"esp> [%s] %s\n",qPrintable(phase),cmd.constData());
    // A board left streaming by an earlier session can swallow the first SYNC; ask again soon.
    m_phase=phase;m_deadline=now()+(phase=="sync"?1000:3000);
    if(!m_serial->writeBytes(cmd+'\n'))fail("Cannot send ESP-SDR command");
}
void EspSpectrum::fail(const QString&message){
    m_serial->disconnectPort();m_status=message;m_phase="failed";m_deadline=0;m_running=false;m_timer.stop();emit changed();
}
void EspSpectrum::receive(const QByteArray&data){
    if(m_phase=="disconnected"||m_phase=="failed"||m_phase=="remote-id"||m_phase=="booting")return;
    for(const auto&e:m_decoder.feed(data)){
        if(e.kind==EspProtocol::Event::Error){fail(e.text);break;}
        if(e.kind==EspProtocol::Event::Line){line(e.text);continue;}
        if(e.kind==EspProtocol::Event::Iq){save(e);continue;}
        if(e.kind==EspProtocol::Event::Stats){m_coverage=qFromLittleEndian<quint16>(e.data.constData()+8)/10.0;m_dirty=true;continue;}
        if(!m_running&&m_phase!="stopping")continue;
        if(e.kind==EspProtocol::Event::Spectrum){
            const auto seq=qFromLittleEndian<quint32>(e.data.constData()+4);
            if(m_haveSequence&&seq>m_sequence+1)m_lost+=seq-m_sequence-1;
            m_haveSequence=true;m_sequence=seq;++m_frames;m_lastFrame=now();m_bins=EspProtocol::spectrum(e.data);
            const auto flags=quint8(e.data[22]);
            m_status=(flags&8)?"Live spectrum snapshots · reception has gaps":"Live on-chip spectrum · only a fraction of samples is analyzed";
            m_peak=-100;for(int i=0;i<m_bins.size();++i)if(std::abs(i-m_bins.size()/2)>2&&i>8&&i<m_bins.size()-8)m_peak=std::max(m_peak,m_bins[i]);
            updateActivity(m_bins);
            m_dirty=true;
        }else if(e.kind==EspProtocol::Event::IqStream){
            EspProtocol::StreamFrame frame;
            if(!EspProtocol::streamFrame(e.data,frame))continue;
            if(m_haveSequence&&frame.sequence>m_sequence+1)m_lost+=frame.sequence-m_sequence-1;
            else if(frame.flags&3)++m_lost;         // the firmware reports a gap or dropped frames itself
            m_haveSequence=true;m_sequence=frame.sequence;++m_frames;m_lastFrame=now();
            if(m_engine->reserve(frame.iq8.size(),quint32(m_streamRate)))
                QMetaObject::invokeMethod(m_engine,[engine=m_engine,iq=frame.iq8,centre=quint64(std::llround(m_frequency*1e6)),rate=quint32(m_streamRate)]{
                    engine->process(iq,centre,rate,RadioEngine::Cs8Conjugate,false);},Qt::QueuedConnection);
            else ++m_lost;
            if(m_frames%64==1)emit changed();
        }
    }
}
void EspSpectrum::updateActivity(const QVector<double>&bins){
    // Share of spectrum frames in which a Wi-Fi channel held energy well above
    // the floor. Limited by FFT coverage: short bursts can be missed entirely.
    const int n=int(bins.size());
    if(n<64||m_rate<=0)return;
    if(m_busy.size()!=14)m_busy=QVector<double>(14,0.0);
    auto sorted=bins;std::nth_element(sorted.begin(),sorted.begin()+n/5,sorted.end());
    const double floor=sorted[n/5],binMhz=m_rate/1e6/n;
    QVariantList list;
    for(int ch=1;ch<=13;++ch){
        const double centre=2412+5*(ch-1);
        const int b0=int((centre-9-m_frequency)/binMhz+n/2.0),b1=int((centre+9-m_frequency)/binMhz+n/2.0);
        if(b0<2||b1>=n-2)continue;
        double sum=0;for(int b=b0;b<=b1;++b)sum+=std::pow(10.0,bins[b]/10.0);
        const bool busy=10*std::log10(sum/(b1-b0+1))>floor+8;
        m_busy[ch]=m_busy[ch]*0.97+(busy?0.03:0.0);
        list.append(QVariantMap{{"channel",ch},{"mhz",centre},{"percent",m_busy[ch]*100}});
    }
    if(++m_activityTick%5==0){m_activity=list;emit activityChanged();}
}
void EspSpectrum::discover(){
    m_queries.clear();
    if(m_caps.contains("RXLIMITS"))m_queries.append("LIMITS?");
    if(m_caps.contains("TUNEEXT"))m_queries.append("RANGE?");
    if(m_caps.contains("GPIO"))m_queries.append("GPIO?");
    m_queries.append("SPECINFO?");
    command("discover",m_queries.first());
}
void EspSpectrum::line(const QString&text){
    if(text.startsWith('{')&&!m_available){
        auto o=QJsonDocument::fromJson(text.toUtf8()).object();
        if(o.value("type")=="status"&&o.value("msg").toString().contains("scanning",Qt::CaseInsensitive)){
            m_phase="remote-id";m_deadline=0;m_status="Remote ID firmware connected · raw I/Q requires ESP-SDR firmware";emit changed();
        }return;
    }
    const bool error=text.startsWith("ERR");
    if(qEnvironmentVariableIsSet("QINDASDR_ESP_TRACE"))std::fprintf(stderr,"esp< [%s] %s\n",qPrintable(m_phase),qPrintable(text.left(160)));
    if(m_phase=="sync"){if(text=="SYNC "+m_nonce)command("info","INFO");return;}
    if(m_phase=="info"){
        const auto match=QRegularExpression("^([A-Za-z0-9]+) ([0-9]+) burst ([0-9]+)$").match(text);
        if(!match.hasMatch()){if(error)fail("ESP-SDR: "+text);return;}
        if(match.captured(2).toInt()<6){fail("ESP-SDR firmware protocol is too old for this client");return;}
        m_family=match.captured(1);m_maxCapture=std::clamp(match.captured(3).toInt(),256,65536);
        m_captureSamples=std::clamp(QSettings().value("espSdr/captureSamples",m_maxCapture).toInt(),256,m_maxCapture);
        m_available=true;m_serial->setSdrMode(true);command("version","VERSION?");emit changed();return;
    }
    if(m_phase=="version"){if(text.startsWith("VERSION "))m_firmware=text.mid(8);else if(!error)return;command("caps","CAPS");return;}
    if(m_phase=="caps"){
        if(text.startsWith("CAPS")){m_caps=text.mid(4).split(' ',Qt::SkipEmptyParts);m_stats=m_caps.contains("SPECSTAT");discover();}
        else if(error)fail("ESP-SDR: "+text);
        return;
    }
    if(m_phase=="discover"){
        // A feature that answers ERR is simply left unavailable.
        if(!m_queries.isEmpty())m_queries.removeFirst();
        if(text.startsWith("LIMITS ")){
            m_limits=EspProtocol::parseLimits(text);
            m_gainIndex=std::clamp(m_gainIndex,m_limits.gainMin,std::max(m_limits.gainMin,m_limits.gainMax));
            if(m_limits.hasBandwidth&&m_bandwidth>0)m_bandwidth=std::clamp(m_bandwidth,m_limits.bandwidthMin,m_limits.bandwidthMax);
        }else if(text.startsWith("RANGE ")){
            // The firmware accepts 100-6000 MHz as tuning attempts; reception was
            // measured on the ESP32-S3 from about 1850 to 2750 MHz.
            const auto fields=text.split(' ');
            m_minMhz=std::max(1850.0,fields.value(1).toDouble());m_maxMhz=std::min(2750.0,fields.value(2,"2750").toDouble());
            if(m_maxMhz<=m_minMhz){m_minMhz=1850;m_maxMhz=2750;}
        }else if(text.startsWith("GPIO"))m_gpio=EspProtocol::parseGpio(text);
        else if(text.startsWith("SPECINFO ")){
            const auto info=QJsonDocument::fromJson(text.mid(9).toUtf8()).object();
            for(const auto&v:info.value("profiles").toArray()){
                const auto p=v.toArray();if(p.size()<5)continue;
                Profile profile{p[0].toInt(),p[1].toInt(),p[2].toInt(),p[3].toInt(),p[4].toInt(),p.size()>5?(p[5].toBool()||p[5].toInt()!=0):info.value("continuous").toBool()};
                if(profile.rate>0&&profile.fft>=256&&profile.fft<=2048)m_profiles.append(profile);
            }
        }
        if(!m_queries.isEmpty()){command("discover",m_queries.first());return;}
        if(m_profiles.isEmpty()&&m_view=="spectrum"){fail("This firmware offers no spectrum profile on this connection · use the native USB port");return;}
        m_desiredFrequency=std::clamp(m_desiredFrequency,m_minMhz,m_maxMhz);
        emit changed();
        configure();
        return;
    }
    if(m_phase=="config"){
        if(m_steps.isEmpty())return;
        const Step step=m_steps.takeFirst();
        if(error&&!step.optional){fail("ESP-SDR rejected "+QString::fromLatin1(step.command)+": "+text);return;}
        runStep();
        return;
    }
    if(m_phase=="oneshot"){
        if(!m_oneshots.isEmpty())m_oneshots.removeFirst();
        const auto fields=text.split(' ');
        if(fields.size()==4&&fields[0]=="OK"&&fields[1]=="GPIO"){
            for(auto&entry:m_gpio){auto pin=entry.toMap();if(pin.value("pin").toInt()==fields[2].toInt()){pin.insert("state",fields[3]);entry=pin;}}
        }else if(error)m_status="ESP-SDR: "+text;
        becomeIdle();
        return;
    }
    if(m_phase=="starting"){
        if(error){
            m_wanted=false;m_deadline=0;m_phase="idle";
            m_status=m_view=="stream"?"This firmware or connection does not provide the continuous I/Q stream ("+text+")":"ESP-SDR could not start the spectrum ("+text+")";
            emit changed();return;
        }
        const auto fields=text.split(' ');
        if(m_view=="spectrum"&&text.startsWith("SPEC ")){
            if(fields.size()!=5||fields[1].toInt()!=m_active.fft||fields[2].toInt()!=m_active.rate){fail("Unexpected ESP-SDR spectrum header");return;}
            m_status="Receiving raw-radio spectrum over USB";
        }else if(m_view=="stream"&&text.startsWith("IQS ")){
            if(fields.size()<7||fields[1].toDouble()<=0||fields[2].toInt()!=m_decimation||fields[3].toInt()!=8){fail("Unexpected ESP-SDR I/Q stream header");return;}
            // Verified on hardware: the first field is the 16 MS/s ring rate, so the
            // delivered rate is that divided by the decimation.
            m_streamRate=fields[1].toDouble()/m_decimation;
            m_status=QString("Continuous I/Q · %1 kS/s · gaps are counted, never hidden").arg(m_streamRate/1e3,0,'g',4);
        }else return;
        m_running=true;m_haveSequence=false;m_lastFrame=now();m_deadline=0;m_phase="stream";emit changed();
        // Requests that arrived while the stream was still starting are honoured now.
        if(m_capturePending){m_capturePending=false;m_reconfigurePending=false;requestStop("capture");}
        else if(!m_oneshots.isEmpty()){m_reconfigurePending=false;requestStop("oneshot");}
        else if(m_reconfigurePending){m_reconfigurePending=false;requestStop("tune");}
        return;
    }
    if(text.startsWith("SPECEND ")||text.startsWith("IQSEND ")){
        const auto fields=text.split(' ');m_running=false;m_deadline=0;
        const auto next=m_next;m_next.clear();m_phase="idle";
        if(fields.value(1)!="0"){m_wanted=false;m_status="ESP-SDR capture stopped: "+text;emit changed();return;}
        if(next=="capture")capture();else becomeIdle();
        return;
    }
    if(m_phase=="iq"&&error){
        // A refused snapshot is not a broken link; say so and carry on.
        m_deadline=0;m_phase="idle";m_status="ESP-SDR snapshot was refused ("+text+")";emit changed();
        if(m_wanted)begin();
        return;
    }
    if(error&&m_phase!="stream"&&m_phase!="stopping")fail("ESP-SDR: "+text);
}
void EspSpectrum::becomeIdle(){
    m_phase="idle";m_deadline=0;
    if(!m_oneshots.isEmpty()){command("oneshot",m_oneshots.first());return;}
    if(m_wanted)configure();
    else{m_status=m_view=="stream"?"ESP-SDR ready · I/Q stream stopped":"ESP-SDR ready · spectrum stopped";emit changed();}
}
void EspSpectrum::configure(){
    m_reconfigurePending=false;
    m_frequency=m_desiredFrequency;m_bins.clear();m_coverage=-1;emit resetPlot();
    QSettings().setValue("espSdr/frequency",m_frequency);
    // In the stream view the local oscillator sits 4 MHz (a quarter of the
    // 16 MS/s ring) below the wanted centre so its leakage falls outside the
    // band; the firmware shifts the wanted centre back to zero (mode 2).
    const double lo=m_frequency-(m_view=="stream"&&m_offsetLo?4.0:0.0);
    const int whole=int(std::lround(lo)),fine=int(std::lround((lo-whole)*1000));
    m_loMhz=whole+fine/1000.0;
    m_steps.clear();
    if(fine!=m_fofs){m_steps.append({"FOFS "+QByteArray::number(fine),true});m_fofs=fine;}
    m_steps.append({"FREQ "+QByteArray::number(whole),false});
    m_steps.append({m_manualGain?"GAIN MANUAL "+QByteArray::number(m_gainIndex):QByteArray("GAIN HARDWARE"),false});
    if(m_limits.hasBandwidth)m_steps.append({"BANDWIDTH "+QByteArray::number(m_bandwidth,'f',m_bandwidth==std::floor(m_bandwidth)?0:1),true});
    m_steps.append({m_dcTracking?"DC 1":"DC 0",true});
    emit changed();
    runStep();
}
void EspSpectrum::runStep(){
    if(!m_steps.isEmpty()){command("config",m_steps.first().command);return;}
    m_deadline=0;
    if(m_wanted)begin();
    else{m_phase="idle";m_status="ESP-SDR ready · stopped";emit changed();}
}
void EspSpectrum::begin(){
    if(m_view=="stream"){
        pushConfig();
        QMetaObject::invokeMethod(m_engine,&RadioEngine::resetStream,Qt::QueuedConnection);
        // IQS <ms> <decimation> <bits> <rate code 6 = 16 MS/s> <shift> <mode>
        command("starting",QString("IQS 0 %1 8 6 7 %2").arg(m_decimation).arg(m_offsetLo?2:0).toLatin1());
        return;
    }
    const Profile*profile=chosenProfile();
    if(!profile){fail("No spectrum profile is available on this connection");return;}
    m_active=*profile;m_rate=profile->rate;
    command("starting",QString("SPEC 0 %1 %2 %3 %4 %5%6").arg(profile->stride).arg(profile->units).arg(m_maxDetector?1:0).arg(profile->code).arg(profile->fft).arg(m_stats?" 1":"").toLatin1());
}
void EspSpectrum::requestStop(const QString&next){m_next=next;m_phase="stopping";m_deadline=now()+4000;if(!m_serial->writeBytes("\n"))fail("Unable to stop ESP-SDR stream");}
void EspSpectrum::reconfigure(){
    if(!m_available)return;
    if(m_phase=="stream")requestStop("tune");
    else if(m_phase=="idle"){if(m_wanted)configure();}
    else m_reconfigurePending=true;          // mid-command: apply as soon as the stream is up
}
void EspSpectrum::start(){m_wanted=true;if(m_available&&m_phase=="idle")configure();}
void EspSpectrum::stop(){m_wanted=false;if(m_running&&m_phase=="stream")requestStop({});}
void EspSpectrum::tune(double mhz){
    if(!std::isfinite(mhz)||mhz<m_minMhz||mhz>m_maxMhz)return;
    m_desiredFrequency=std::round(mhz*1000)/1000;     // the firmware tunes in 1 kHz steps
    if(!m_available){m_frequency=m_desiredFrequency;QSettings().setValue("espSdr/frequency",m_frequency);emit changed();return;}
    reconfigure();
}
void EspSpectrum::setView(const QString&view){
    const QString wanted=view=="stream"?"stream":"spectrum";
    if(wanted==m_view)return;
    m_view=wanted;QSettings().setValue("espSdr/view",m_view);
    m_bins.clear();m_activity.clear();emit activityChanged();emit resetPlot();emit changed();
    reconfigure();
}
void EspSpectrum::setSpectrumRate(int hz){if(hz==m_wantRate)return;m_wantRate=hz;QSettings().setValue("espSdr/rate",hz);emit changed();if(m_view=="spectrum")reconfigure();}
void EspSpectrum::setFftBins(int bins){if(bins==m_wantFft)return;m_wantFft=bins;QSettings().setValue("espSdr/fft",bins);emit changed();if(m_view=="spectrum")reconfigure();}
void EspSpectrum::setMaxDetector(bool on){if(on==m_maxDetector)return;m_maxDetector=on;QSettings().setValue("espSdr/maxDetector",on);emit changed();if(m_view=="spectrum")reconfigure();}
void EspSpectrum::setDcTracking(bool on){if(on==m_dcTracking)return;m_dcTracking=on;QSettings().setValue("espSdr/dcTracking",on);emit changed();reconfigure();}
void EspSpectrum::setManualGain(bool on){if(on==m_manualGain)return;m_manualGain=on;QSettings().setValue("espSdr/manualGain",on);emit changed();reconfigure();}
void EspSpectrum::setGainIndex(int index){
    // Before the board has reported its limits, keep the request and clamp it on discovery.
    index=m_limits.valid?std::clamp(index,m_limits.gainMin,std::max(m_limits.gainMin,m_limits.gainMax)):std::max(0,index);
    if(index==m_gainIndex)return;
    m_gainIndex=index;QSettings().setValue("espSdr/gainIndex",index);emit changed();
    if(m_manualGain)reconfigure();
}
void EspSpectrum::setBandwidth(double mhz){
    if(!std::isfinite(mhz)||mhz<0)return;
    if(mhz>0&&m_limits.hasBandwidth)mhz=std::clamp(mhz,m_limits.bandwidthMin,m_limits.bandwidthMax);
    if(mhz==m_bandwidth)return;
    m_bandwidth=mhz;QSettings().setValue("espSdr/bandwidth",mhz);emit changed();reconfigure();
}
void EspSpectrum::setCaptureSamples(int samples){samples=std::clamp(samples,256,m_maxCapture);if(samples==m_captureSamples)return;m_captureSamples=samples;QSettings().setValue("espSdr/captureSamples",samples);emit changed();}
void EspSpectrum::setCaptureRateCode(int code){if((code!=0&&code!=1&&code!=6)||code==m_captureCode)return;m_captureCode=code;QSettings().setValue("espSdr/captureCode",code);emit changed();}
void EspSpectrum::setCaptureTenBit(bool on){if(on==m_captureTenBit)return;m_captureTenBit=on;QSettings().setValue("espSdr/captureTenBit",on);emit changed();}
void EspSpectrum::setStreamDecimation(int decimation){
    if(decimation<64||decimation>1024||(decimation&(decimation-1))||decimation==m_decimation)return;
    m_decimation=decimation;QSettings().setValue("espSdr/decimation",decimation);emit changed();
    if(m_view=="stream")reconfigure();
}
void EspSpectrum::setStreamOffsetLo(bool on){if(on==m_offsetLo)return;m_offsetLo=on;QSettings().setValue("espSdr/offsetLo",on);emit changed();if(m_view=="stream")reconfigure();}
void EspSpectrum::setDemod(const QString&name){
    const auto mode=Sdr::modeFromName(name);
    if(mode==m_config.demod.mode)return;
    m_config.demod.mode=mode;m_config.demod.bandwidthHz=Sdr::defaultBandwidth(mode);
    QSettings().setValue("espSdr/demod",Sdr::modeName(mode));pushConfig();emit changed();
}
void EspSpectrum::setListenBandwidth(double hz){
    const auto limits=Sdr::bandwidthLimits(m_config.demod.mode);
    if(!std::isfinite(hz)||limits.second<=0)return;
    hz=std::clamp(hz,limits.first,limits.second);
    if(hz==m_config.demod.bandwidthHz)return;
    m_config.demod.bandwidthHz=hz;QSettings().setValue("espSdr/listenBandwidth",hz);pushConfig();emit changed();
}
void EspSpectrum::setVolume(double volume){volume=std::clamp(volume,0.0,1.5);if(volume==m_config.volume)return;m_config.volume=volume;QSettings().setValue("espSdr/volume",volume);pushConfig();emit changed();}
void EspSpectrum::setMuted(bool muted){if(muted==m_config.muted)return;m_config.muted=muted;pushConfig();emit changed();}
void EspSpectrum::setSquelch(bool on){if(on==squelch())return;m_config.squelchMode=on?1:0;QSettings().setValue("espSdr/squelch",on);pushConfig();emit changed();}
void EspSpectrum::setGpio(int pin,const QString&state){
    bool known=false;
    for(const auto&entry:m_gpio)known=known||entry.toMap().value("pin").toInt()==pin;
    if(!m_available||!known||(state!="Z"&&state!="0"&&state!="1"))return;
    // GPIO commands are only legal between captures, so the stream is paused around them.
    m_oneshots.append(QString("GPIO %1 %2").arg(pin).arg(state).toLatin1());
    if(m_phase=="stream")requestStop("oneshot");else if(m_phase=="idle")becomeIdle();
}
void EspSpectrum::captureSnapshot(){
    if(!m_available)return;
    if(m_phase=="stream")requestStop("capture");else if(m_phase=="idle")capture();else m_capturePending=true;
}
void EspSpectrum::capture(){
    m_captureBits=m_captureTenBit?20:16;
    m_decoder.expectIq(m_captureBits);
    command("iq",QString("%1 %2 %3").arg(m_captureTenBit?"CAP20":"CAP16").arg(m_captureSamples).arg(m_captureCode).toLatin1());
}
void EspSpectrum::save(const EspProtocol::Event&e){
    m_deadline=0;m_phase="idle";
    const QString folder=m_storage.isEmpty()?QString():m_storage+"/esp-captures";
    auto resume=[this]{if(m_wanted)begin();else emit changed();};
    if(folder.isEmpty()){m_status="Snapshot received and verified · not saved in this mode";resume();return;}
    QDir().mkpath(folder);quint64 bytes=0;QDirIterator it(folder,QDir::Files,QDirIterator::Subdirectories);while(it.hasNext()){it.next();bytes+=it.fileInfo().size();}
    if(bytes+quint64(e.data.size())>64*1024*1024){m_status="ESP32 capture storage reached 64 MiB · move saved files to free space";m_wanted=false;emit changed();return;}
    const bool tenBit=m_captureBits==20;
    const auto timestamp=QDateTime::currentDateTimeUtc();
    const QString path=folder+"/"+timestamp.toString("yyyyMMdd-HHmmss-zzz")+"-"+QString::number(m_loMhz,'f',3)+"MHz."+(tenBit?"esp-iq10":"esp-iq8");
    QJsonObject info{
        {"format",tenBit?"packed signed 10-bit pairs, 20 bits per sample, least significant bit first: I in bits 0-9, -Q in bits 10-19 (negate Q for standard IQ)"
                        :"interleaved signed 8-bit I,-Q (negate Q for standard IQ)"},
        {"center_frequency_hz",m_loMhz*1e6},{"sample_rate_hz",rateForCode(m_captureCode)},{"samples",e.samples},{"capture_us",e.captureUs},
        {"received_utc",timestamp.toString(Qt::ISODateWithMs)},{"crc32",QString::number(EspProtocol::crc32(e.data),16)},{"crc_verified",true},{"firmware",m_firmware},
        {"gain",m_manualGain?QString("manual index %1 (not dB)").arg(m_gainIndex):QString("hardware AGC")},
        {"analog_bandwidth_mhz",m_limits.hasBandwidth?QJsonValue(m_bandwidth==0?QString("widest"):QString::number(m_bandwidth)):QJsonValue("not reported")},
        {"reception","One short snapshot; not continuous recording"}};
    auto write=[](const QString&name,const QByteArray&data){QSaveFile f(name);if(!f.open(QIODevice::WriteOnly))return false;f.setPermissions(QFile::ReadOwner|QFile::WriteOwner);return f.write(data)==data.size()&&f.commit();};
    if(!write(path,e.data)||!write(path+".json",QJsonDocument(info).toJson())){m_wanted=false;m_status="Could not save ESP32 I/Q capture and metadata";emit changed();return;}
    m_saved=path;m_status="Saved verified I/Q snapshot";emit changed();
    if(m_wanted)begin();
}
void EspSpectrum::openCaptures(){
    if(m_storage.isEmpty())return;
    QDir().mkpath(m_storage+"/esp-captures");QDesktopServices::openUrl(QUrl::fromLocalFile(m_storage+"/esp-captures"));
}
void EspSpectrum::startIqRecording(int seconds){
    if(m_storage.isEmpty()||m_view!="stream"||!m_running)return;
    const qint64 limit=seconds>0?qint64(seconds*m_streamRate*2):0;
    const QString hardware=QString("%1 ESP-SDR continuous stream, 16 MS/s decimated by %2, 8-bit").arg(m_family.isEmpty()?QString("ESP32"):m_family).arg(m_decimation);
    QMetaObject::invokeMethod(m_engine,[engine=m_engine,directory=m_storage+"/esp-recordings",hardware,limit]{engine->startIqRecording(directory,hardware,limit);},Qt::QueuedConnection);
}
void EspSpectrum::stopIqRecording(){QMetaObject::invokeMethod(m_engine,&RadioEngine::stopIqRecording,Qt::QueuedConnection);}
void EspSpectrum::startAudioRecording(){
    if(m_storage.isEmpty()||!listening())return;
    QMetaObject::invokeMethod(m_engine,[engine=m_engine,directory=m_storage+"/esp-recordings"]{engine->startAudioRecording(directory);},Qt::QueuedConnection);
}
void EspSpectrum::stopAudioRecording(){QMetaObject::invokeMethod(m_engine,&RadioEngine::stopAudioRecording,Qt::QueuedConnection);}
QVariantMap EspSpectrum::snapshot()const{
    return {{"connected",m_available},{"running",m_running},{"status",m_status},{"chip",m_family},{"view",m_view},{"center_mhz",m_frequency},
        {"tunable_mhz",QString("%1-%2").arg(m_minMhz).arg(m_maxMhz)},{"sample_rate_hz",sampleRate()},{"fft_bins",m_view=="spectrum"?m_active.fft:m_config.fftSize},
        {"fft_coverage_percent",m_coverage},{"gain",m_manualGain?QString("manual index %1").arg(m_gainIndex):QString("hardware AGC")},
        {"analog_bandwidth_mhz",m_bandwidth},{"peak_relative_dbfs",m_peak},{"frames",qulonglong(m_frames)},{"lost_frames",qulonglong(m_lost)},
        {"crc_errors",qulonglong(m_decoder.crcErrors())},{"wifi_channel_activity_percent",m_activity},{"demodulator",demod()},{"capabilities",m_caps}};
}
