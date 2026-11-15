// SPDX-License-Identifier: LGPL-3.0-or-later
#include "receiver.h"
#include "scanner.h"
#include "bookmarks.h"
#include "bandplan.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QThread>
#include <cmath>
#include <cstdio>
int main(int argc,char**argv) {
    QCoreApplication app(argc,argv);
    app.setOrganizationName("QindaSDRTests");app.setApplicationName("ReceiverLifecycle");
    QTemporaryDir dir;
    qputenv("XDG_CONFIG_HOME",dir.path().toUtf8());
    qputenv("PATH",dir.path().toUtf8());
    qunsetenv("QINDASDR_RTL_HELPER");
    auto write=[&](const QString&name,const QByteArray&script){
        QFile f(dir.filePath(name));if(!f.open(QIODevice::WriteOnly))return false;
        f.write(script);f.close();return f.setPermissions(QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner);
    };
    int failures=0;
    auto require=[&](bool ok,const char*text){if(!ok){++failures;std::fprintf(stderr,"FAIL: %s\n",text);}};
    auto spin=[](int ms){QElapsedTimer t;t.start();while(t.elapsed()<ms){QCoreApplication::processEvents();QThread::msleep(5);}};
    auto until=[&](auto condition,int ms){QElapsedTimer t;t.start();while(t.elapsed()<ms&&!condition()){QCoreApplication::processEvents();QThread::msleep(5);}return condition();};
    // Simulated child tools exercise ownership and errors; no physical radio is opened.
    require(write("dump1090",R"(#!/bin/sh
echo 'fixture decoder active' >&2
while :; do /bin/sleep 1; done
)"),"write decoder fixture");
    require(write("qindasdr-rtl",R"(#!/bin/sh
echo 'fixture USB busy' >&2
exit 7
)"),"write error fixture");
    {
        Receiver receiver;
        receiver.sky();spin(100);
        require(receiver.running()&&receiver.mode()=="sky","start sky process");
        require(receiver.diagnostic().contains("fixture decoder"),"capture driver diagnostics");
        receiver.tune(101.1);spin(200);
        require(!receiver.running()&&receiver.mode()=="spectrum","mode switch and failed child exit");
        require(receiver.status().contains("exit 7")&&receiver.diagnostic().contains("USB busy"),"actionable exit status");
        receiver.sky();spin(100);receiver.stop();
        require(!receiver.running()&&receiver.status().startsWith("Stopped"),"release owned child");
        receiver.tune(2000);require(!receiver.running()&&receiver.mode()=="sky","invalid tune must not start");
        receiver.setGain(-1);require(receiver.gain()==49.6,"reject invalid gain");
        QFile::remove(dir.filePath("dump1090"));receiver.start();
        require(!receiver.running()&&receiver.status().contains("Missing"),"missing receiver program");
        // A helper that explains its own failure keeps that explanation in the status line.
        require(write("qindasdr-rtl","#!/bin/sh\necho 'QRTL {\"event\":\"error\",\"message\":\"Cannot open the RTL-SDR. Another program may be using it\"}' >&2\nexit 4\n"),"write busy fixture");
        receiver.tune(101.1);spin(250);
        require(!receiver.running()&&receiver.status().contains("Another program")&&receiver.status().contains("exit 4"),"device-in-use is reported, never worked around");
        // Garbage instead of framed I/Q must stop cleanly instead of being displayed.
        require(write("qindasdr-rtl","#!/bin/sh\n/bin/head -c 200000 /dev/zero\n/bin/sleep 5\n"),"write unframed fixture");
        receiver.tune(101.1);require(until([&]{return !receiver.running();},3000)&&receiver.status().contains("expected format"),"unframed stream rejected");
    }
    // The synthetic-station fixture speaks the real framed protocol.
    require(argc>1&&QFile::exists(QString::fromLocal8Bit(argv[1])),"synthetic helper path supplied");
    if(argc>1){
        qputenv("QINDASDR_RTL_HELPER",argv[1]);
        Receiver receiver;
        receiver.setStorageDirectory(dir.filePath("data"));
        int frames=0,retunes=0;
        QObject::connect(&receiver,&Receiver::spectrumFrame,&app,[&]{++frames;});
        QObject::connect(&receiver,&Receiver::retuned,&app,[&]{++retunes;});
        receiver.setAutoMode(false);receiver.setDemod("off");receiver.setGainAssist(false);
        receiver.tune(100.0);
        require(until([&]{return frames>=8;},4000),"spectra arrive from framed I/Q");
        require(receiver.running()&&receiver.status().startsWith("Live I/Q")&&receiver.tuner()=="TEST","live status and tuner identity");
        require(receiver.gains().size()==6&&receiver.gains().last().toDouble()==49.6,"gain steps come from the device");
        require(std::abs(receiver.peakFrequency()-100.3)<0.08,"strongest signal at the synthetic station");
        // Live retune: same child process, spectrum follows, nothing restarts.
        frames=0;receiver.tune(100.6);
        require(until([&]{return frames>=8&&std::abs(receiver.lastCentreHz()-100.6e6)<1;},4000),"capture centre moves without a restart");
        require(retunes==1&&receiver.running()&&std::abs(receiver.peakFrequency()-100.3)<0.08,"signal keeps its true frequency after retune");
        receiver.setGain(20.0);require(until([&]{return receiver.gain()==20.7;},2000),"gain applied live and reported as the tuner's nearest step");
        // Tuned channel inside the view: no hardware retune, measured carrier level.
        receiver.setDemod("wfm");receiver.setVfo(100.3);
        require(retunes==1&&std::abs(receiver.vfo()-100.3)<1e-9&&std::abs(receiver.vfoOffset()+300000)<1,"in-view tuning only moves the channel");
        require(until([&]{return std::abs(receiver.signalDb()-20*std::log10(0.30))<1.5;},4000),"channel level matches the synthetic carrier");
        require(receiver.snrDb()>20&&receiver.squelchOpen(),"signal stands above the measured noise");
        receiver.setSquelchMode(1);receiver.setVfo(100.9);
        require(until([&]{return !receiver.squelchOpen()&&receiver.signalDb()<-45;},4000),"automatic squelch closes on an empty channel");
        receiver.setVfo(100.3);require(until([&]{return receiver.squelchOpen();},3000),"automatic squelch opens on a signal");
        receiver.setSquelchMode(0);
        const auto found=receiver.findSignals(10);
        require(!found.isEmpty()&&std::abs(found.first().toMap().value("mhz").toDouble()-100.3)<0.03,"signal finder locates the station");
        if(found.isEmpty()||std::abs(found.first().toMap().value("mhz").toDouble()-100.3)>=0.03)for(const auto&f:found)std::fprintf(stderr,"  found %.4f MHz %.1f kHz %.1f dB\n",f.toMap().value("mhz").toDouble(),f.toMap().value("bandwidthKhz").toDouble(),f.toMap().value("snrDb").toDouble());
        require(receiver.band().value("name")=="FM broadcast"&&receiver.describeBand(162.55).value("name")=="NOAA Weather Radio","band plan lookup");
        receiver.clickTune(100.33);require(std::abs(receiver.vfo()-100.3)<1e-6,"click snaps to the broadcast channel grid");
        receiver.setStep(200000);receiver.nudge(1);require(std::abs(receiver.vfo()-100.5)<1e-6,"step tuning");
        receiver.setVfo(100.3);
        // Recordings: bounded raw I/Q with SigMF metadata, and WAV audio.
        receiver.startIqRecording(1);
        require(until([&]{return receiver.recording().value("iqActive").toBool();},2000),"I/Q recording starts");
        require(until([&]{return !receiver.recording().value("iqActive").toBool();},5000),"I/Q recording stops at its time limit");
        const QString iq=receiver.recording().value("iqPath").toString();
        require(QFileInfo(iq).size()>=2048000*2&&QFileInfo(iq).size()<2048000*2+65536,"I/Q file holds the requested second");
        QFile meta(QString(iq).replace(".sigmf-data",".sigmf-meta"));
        require(meta.open(QIODevice::ReadOnly),"SigMF metadata written");
        const auto sigmf=QJsonDocument::fromJson(meta.readAll()).object();
        require(sigmf.value("global").toObject().value("core:datatype")=="cu8"&&sigmf.value("global").toObject().value("core:sample_rate").toDouble()==2048000,"SigMF datatype and rate");
        require(sigmf.value("captures").toArray().first().toObject().value("core:frequency").toDouble()==100.6e6,"SigMF records the capture centre");
        receiver.startAudioRecording();spin(900);receiver.stopAudioRecording();
        require(until([&]{return !receiver.recording().value("audioActive").toBool()&&receiver.recording().value("audioSeconds").toDouble()>0.4;},3000),"audio recording saved");
        QFile wav(receiver.recording().value("audioPath").toString());
        require(wav.open(QIODevice::ReadOnly)&&wav.read(4)=="RIFF"&&wav.size()>44+48000,"WAV file is well formed");
        // Sample rate changes live as well.
        receiver.setSampleRate(1024000);
        require(until([&]{return receiver.lastRate()==1024000;},4000),"sample rate changes without a restart");
        receiver.setSampleRate(2048000);require(until([&]{return receiver.lastRate()==2048000;},4000),"sample rate restored");
        receiver.setBiasTee(true);require(until([&]{return !receiver.biasTee();},2000),"unsupported antenna power is reported and switched back off");
        // Scanner: seek stops on the next station, survey lists every one in range.
        Scanner scanner(&receiver);
        receiver.setAutoMode(true);receiver.tune(100.3);receiver.setDemod("wfm");
        scanner.seek(1);
        require(until([&]{return !scanner.active();},15000)&&std::abs(receiver.vfo()-101.9)<0.05,"seek up stops on the next station");
        scanner.seek(-1);
        require(until([&]{return !scanner.active();},15000)&&std::abs(receiver.vfo()-100.3)<0.05,"seek down returns to the previous station");
        QVariantList surveyed;
        QObject::connect(&scanner,&Scanner::surveyFinished,&app,[&](const QVariantList&r){surveyed=r;});
        scanner.survey(99.0,106.0);
        require(until([&]{return !scanner.active();},30000),"survey completes");
        int matched=0;
        for(const double station:{100.3,101.9,104.5})for(const auto&r:surveyed)if(std::abs(r.toMap().value("mhz").toDouble()-station)<0.05){++matched;break;}
        require(matched==3,"survey finds all three synthetic stations");
        require(std::abs(receiver.vfo()-100.3)<0.05,"survey restores the previous tuning");
        require(scanner.activity("weather")&&until([&]{return !scanner.active();},10000)&&std::abs(receiver.vfo()-162.55)<1e-6&&receiver.demod()=="nfm","weather preset tunes the strongest channel");
        require(!scanner.activity("no-such-preset"),"unknown preset rejected");
        receiver.stop();
        // The same preset from a cold start, as when the application launches into it.
        require(scanner.activity("weather")&&until([&]{return !scanner.active()&&receiver.running();},12000)&&std::abs(receiver.vfo()-162.55)<1e-6,"preset works while the receiver is still starting");
        receiver.stop();
        require(!receiver.running()&&receiver.status().startsWith("Stopped"),"synthetic helper released");
        qunsetenv("QINDASDR_RTL_HELPER");
    }
    {
        Bookmarks memory;
        require(memory.add("Test",162.55,"nfm",16000)&&!memory.add("Duplicate",162.55,"nfm",16000)&&!memory.add("Bad",-1,"nfm",1),"bookmark validation");
        Bookmarks saved(dir.filePath("bookmarks.json"));
        require(saved.addCommonChannels()>10&&saved.addCommonChannels()==0,"common channels added once");
        Bookmarks restored(dir.filePath("bookmarks.json"));
        require(restored.items().size()==saved.items().size()&&restored.items().first().toMap().value("mhz").toDouble()<restored.items().last().toMap().value("mhz").toDouble(),"bookmarks persist sorted by frequency");
        require(std::abs(Bandplan::snap(101.08e6)-101.1e6)<1&&std::abs(Bandplan::snap(162.546e6)-162.55e6)<1&&Bandplan::snap(900.123e6)!=0,"channel grids");
        require(Bandplan::find(300e3)==nullptr&&QString(Bandplan::find(121.5e6)->mode)=="am","band lookup edges");
    }
    std::printf("Receiver lifecycle: %s\n",failures?"FAILED":"passed");
    return failures?1:0;
}
