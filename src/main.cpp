// SPDX-License-Identifier: LGPL-3.0-or-later
#include "receiver.h"
#include "spectrum_plot.h"
#include "scanner.h"
#include "bookmarks.h"
#include "audio_output.h"
#include "ble_scanner.h"
#include "drone_log.h"
#include "aircraft_map.h"
#include "map_settings.h"
#include "packet_capture.h"
#include "serial_receiver.h"
#include "esp_spectrum.h"
#include "assistant.h"
#include <QTemporaryDir>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QCommandLineParser>
#include <QJsonArray>
#include <QJsonDocument>
#include <QFile>
#include <QIcon>
#include <QLockFile>
#include <QStandardPaths>
#include <QTimer>
#include <QSettings>
#include <QDateTime>
#include <cstdio>
int main(int argc,char**argv) {
    QGuiApplication app(argc,argv);
    app.setApplicationName("QindaSDR");app.setOrganizationName("Qinda");
    app.setDesktopFileName("org.qinda.SDR");
    app.setWindowIcon(QIcon(":/data/qindasdr.svg"));
    QCommandLineParser options;
    options.setApplicationDescription("QindaTK radio receiver, aircraft and spectrum observatory");
    options.addHelpOption();
    options.addOption({"check","Check the UI without opening a receiver"});
    options.addOption({"sky","Start in aircraft mode on 1090 MHz"});
    options.addOption({"drones","Open the drone ID log and lookup view"});
    options.addOption({"packets","Open device capture view (capture starts with its button)"});
    options.addOption({"capture-915","Start 915 MHz automatic burst capture"});
    options.addOption({"capture-433","Start 433.92 MHz automatic burst capture"});
    options.addOption({"esp-port","Connect native USB ESP-SDR or a 115200-baud Remote ID receiver","device"});
    options.addOption({"esp-spectrum","Open the ESP32 raw SDR spectrum view"});
    options.addOption({"esp-snapshot-after","Save an ESP32 I/Q snapshot after N seconds (hardware verification)","seconds"});
    options.addOption({"receiver-location","Save receiver location as latitude,longitude","coordinates"});
    options.addOption({"receiver-label","Label for the saved receiver location","label","SDR receiver"});
    options.addOption({"check-fixture","Load labeled test IDs into the in-memory log (requires --check)"});
    options.addOption({"spectrum","Start the radio centred at MHz","MHz"});
    options.addOption({"demod","Listening mode for --spectrum: off, wfm, nfm, am, usb, lsb or cw","mode"});
    options.addOption({"activity","Start a listening preset: fm, weather, air, ham, aprs, frs, marine, rail or am","id"});
    options.addOption({"panel","Radio side panel to show: listen, tuner, display, signals, decoders or memory","name"});
    options.addOption({"assistant","Open the assistant panel"});
    options.addOption({"ask","Send this request to the assistant 4 s after launch (needs an API key; uses the network)","text"});
    options.addOption({"mute","Keep the speakers silent (measurements and recordings still run)"});
    options.addOption({"record-audio","Record demodulated audio for N seconds, starting 3 s after launch (verification)","seconds"});
    options.addOption({"record-iq","Record raw I/Q for N seconds, starting 3 s after launch (verification)","seconds"});
    options.addOption({"set","Verification: set object.property=value[@seconds] on radio, espSdr or scanner (repeatable)","assignment"});
    options.addOption({"call","Verification: call object.method[(number)][@seconds] on radio, espSdr or scanner (repeatable)","call"});
    options.addOption({"grab","Save an application screenshot","path"});
    options.addOption({"capture-delay","Seconds before screenshot/report","seconds","2"});
    options.addOption({"quit-after","Close after this many seconds (hardware verification)","seconds"});
    options.addOption({"report","Write receiver state and item geometry as JSON","path"});
    options.addOption({"size","Window size for layout verification, WIDTHxHEIGHT","size"});
    options.process(app);
    const bool check=options.isSet("check");
    const bool captureRequested=options.isSet("capture-915")||options.isSet("capture-433");
    if(options.isSet("capture-915")&&options.isSet("capture-433"))return 2;
    if(options.isSet("check-fixture")&&!check){std::fprintf(stderr,"--check-fixture requires --check\n");return 2;}
    QLockFile lock(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation)+"/qindasdr.lock");
    if(!check&&!lock.tryLock(0)) {std::fprintf(stderr,"QindaSDR is already running. Use its window to switch modes.\n");return 1;}
    qmlRegisterType<SpectrumPlot>("QindaSDR",1,0,"SpectrumPlot");
    qmlRegisterType<AircraftMap>("QindaSDR",1,0,"AircraftMap");
    qmlRegisterUncreatableType<EspSpectrum>("QindaSDR",1,0,"EspReceiver","Application-owned ESP receiver");
    qmlRegisterUncreatableType<MapSettings>("QindaSDR",1,0,"MapSettings","Application-owned settings");
    qmlRegisterUncreatableType<Receiver>("QindaSDR",1,0,"Receiver","Application-owned receiver");
    const QString dataDir=QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    AudioRing radioAudio,espAudio;
    AudioOutput audio;
    audio.addSource(&radioAudio);audio.addSource(&espAudio);
    Receiver radio(nullptr,&radioAudio);
    // --check never writes recordings, bookmarks or logs into the user's data.
    if(!check)radio.setStorageDirectory(dataDir);
    Scanner scanner(&radio);
    Bookmarks bookmarks(check?QString():dataDir+"/bookmarks.json");
    QTemporaryDir captureTestDir;
    PacketCapture packetCapture(&radio,check?captureTestDir.path():dataDir+"/captures");
    MapSettings mapSettings(check);
    if(options.isSet("receiver-location")) {
        const auto parts=options.value("receiver-location").split(',');bool latOk=false,lonOk=false;
        const double lat=parts.value(0).toDouble(&latOk),lon=parts.value(1).toDouble(&lonOk);
        if(parts.size()!=2||!latOk||!lonOk||!mapSettings.setLocation(lat,lon,options.value("receiver-label")))return 2;
    }
    DroneLog droneLog(check?":memory:":dataDir+"/drone-ids.sqlite3");
    BleScanner droneScanner;
    SerialReceiver espReceiver;
    EspSpectrum espSdr(&espReceiver,nullptr,&espAudio);
    if(!check)espSdr.setStorageDirectory(dataDir);
    // --check passes no configuration directory, so it never reads or stores a credential.
    Assistant assistant(&radio,&scanner,&bookmarks,&espSdr,&packetCapture,check?QString():QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation));
    assistant.setImageSource([](const QString&role){auto*plot=SpectrumPlot::find(role);return plot&&plot->hasData()?plot->renderImage(QSize(1200,660)):QImage();});
    QObject::connect(&droneScanner,&BleScanner::identityReceived,&droneLog,&DroneLog::record);
    QObject::connect(&espReceiver,&SerialReceiver::identityReceived,&droneLog,&DroneLog::recordFrom);
    if(options.isSet("check-fixture")) {
        const qint64 now=QDateTime::currentMSecsSinceEpoch();
        for(int i=0;i<8;++i){
            RemoteId::Identity id;id.type=i%2+1;id.aircraftType=2;id.version=2;
            id.value=QString("TEST-%1-000000000%2").arg(i%2?"REG":"SERIAL").arg(i);
            droneLog.record(id,"TEST",-53-i,now-90000);
            droneLog.record(id,"TEST",-50-i,now);
        }
    }
    if(options.isSet("mute"))radio.setMuted(true);
    if(options.isSet("sky"))radio.sky(false);
    if(options.isSet("spectrum")) {
        bool ok=false;double mhz=options.value("spectrum").toDouble(&ok);
        if(!ok||mhz<Receiver::minMHz||mhz>Receiver::maxMHz){std::fprintf(stderr,"Frequency must be between 0.5 and 1766 MHz\n");return 2;}
        radio.tune(mhz,false);
        if(options.isSet("demod"))radio.setDemod(options.value("demod"));
    }
    // The sound device is held only while a channel is actually being demodulated.
    auto audioPolicy=[&]{
        const bool wanted=!check&&((radio.running()&&radio.mode()=="spectrum"&&radio.demod()!="off")||espSdr.listening());
        if(wanted&&!audio.active())audio.start();else if(!wanted&&audio.active())audio.stop();
    };
    QObject::connect(&radio,&Receiver::changed,&audio,audioPolicy);
    QObject::connect(&espSdr,&EspSpectrum::changed,&audio,audioPolicy);
    QObject::connect(&radio,&Receiver::changed,&app,[&]{ if(radio.demod()=="wfm"&&radio.vfo()>=87.9&&radio.vfo()<=107.9)QSettings().setValue("radio/lastFm",radio.vfo()); });
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("radio",&radio);
    engine.rootContext()->setContextProperty("scanner",&scanner);
    engine.rootContext()->setContextProperty("bookmarks",&bookmarks);
    engine.rootContext()->setContextProperty("audioOutput",&audio);
    engine.rootContext()->setContextProperty("packetCapture",&packetCapture);
    engine.rootContext()->setContextProperty("mapSettings",&mapSettings);
    engine.rootContext()->setContextProperty("droneLog",&droneLog);
    engine.rootContext()->setContextProperty("droneScanner",&droneScanner);
    engine.rootContext()->setContextProperty("espReceiver",&espReceiver);
    engine.rootContext()->setContextProperty("espSdr",&espSdr);
    engine.rootContext()->setContextProperty("openEspSpectrum",options.isSet("esp-spectrum"));
    engine.rootContext()->setContextProperty("openDroneLog",options.isSet("drones"));
    engine.rootContext()->setContextProperty("openPacketCapture",options.isSet("packets")||captureRequested);
    engine.rootContext()->setContextProperty("droneTestFixture",options.isSet("check-fixture"));
    engine.rootContext()->setContextProperty("initialPanel",options.value("panel"));
    engine.rootContext()->setContextProperty("assistant",&assistant);
    engine.rootContext()->setContextProperty("openAssistant",options.isSet("assistant")||options.isSet("ask"));
    int warnings=0;
    QObject::connect(&engine,&QQmlEngine::warnings,&app,[&](const QList<QQmlError>&errors){warnings+=errors.size();for(const auto&e:errors)std::fprintf(stderr,"QML: %s\n",qPrintable(e.toString()));});
    engine.load(QUrl("qrc:/qml/Main.qml"));
    if(engine.rootObjects().isEmpty())return 2;
    auto *window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    if(!window)return 2;
    if(options.isSet("size")) {
        auto size=options.value("size").split('x');
        if(size.size()!=2)return 2;
        window->resize(size[0].toInt(),size[1].toInt());
    }
    if(!check){
        if(captureRequested)QTimer::singleShot(150,&packetCapture,[&]{packetCapture.start(options.isSet("capture-433")?433.92:915.0);});
        else if(options.isSet("activity"))QTimer::singleShot(150,&scanner,[&]{if(!scanner.activity(options.value("activity")))std::fprintf(stderr,"Unknown activity\n");});
        else QTimer::singleShot(150,&radio,&Receiver::start);
        if(options.isSet("record-audio"))QTimer::singleShot(3000,&radio,[&]{radio.startAudioRecording();QTimer::singleShot(std::clamp(options.value("record-audio").toInt(),1,600)*1000,&radio,&Receiver::stopAudioRecording);});
        if(options.isSet("record-iq"))QTimer::singleShot(3000,&radio,[&]{radio.startIqRecording(std::clamp(options.value("record-iq").toInt(),1,600));});
    }
    // Scripted property changes and calls let hardware runs be verified without a pointer.
    const QHash<QString,QObject*> scriptable{{"radio",&radio},{"espSdr",&espSdr},{"scanner",&scanner}};
    auto schedule=[&](QString text,bool call){
        int delay=4000;
        const int at=text.lastIndexOf('@');
        if(at>0){delay=int(text.mid(at+1).toDouble()*1000);text=text.left(at);}
        const int dot=text.indexOf('.');
        QObject*target=scriptable.value(text.left(dot));
        if(dot<1||!target){std::fprintf(stderr,"Unknown object in %s\n",qPrintable(text));return;}
        const QString rest=text.mid(dot+1);
        if(!call){
            const int eq=rest.indexOf('=');
            if(eq<1)return;
            QTimer::singleShot(delay,target,[target,name=rest.left(eq).toLatin1(),value=rest.mid(eq+1)]{target->setProperty(name.constData(),value);});
        }else{
            const int paren=rest.indexOf('(');
            const QByteArray method=(paren<0?rest:rest.left(paren)).toLatin1();
            const QString argument=paren<0?QString():rest.mid(paren+1).chopped(1);
            QTimer::singleShot(delay,target,[target,method,argument]{
                bool number=false;const double value=argument.toDouble(&number);
                if(argument.isEmpty())QMetaObject::invokeMethod(target,method.constData());
                else if(number){
                    // Pick the overload the object actually declares, so nothing is logged as missing.
                    const bool takesDouble=target->metaObject()->indexOfMethod(method+"(double)")>=0;
                    if(takesDouble)QMetaObject::invokeMethod(target,method.constData(),Q_ARG(double,value));
                    else QMetaObject::invokeMethod(target,method.constData(),Q_ARG(int,int(value)));
                }
                else if(!number)QMetaObject::invokeMethod(target,method.constData(),Q_ARG(QString,argument));
            });
        }
    };
    if(!check){for(const auto&a:options.values("set"))schedule(a,false);for(const auto&c:options.values("call"))schedule(c,true);}
    if(!check&&options.isSet("ask"))QTimer::singleShot(4000,&assistant,[&]{assistant.ask(options.value("ask"));});
    if(!check&&QSettings().value("droneScanEnabled",true).toBool())
        QTimer::singleShot(300,&droneScanner,[&]{droneScanner.setEnabled(true);});
    if(!check)QTimer::singleShot(450,&espReceiver,[&]{
        if(options.isSet("esp-port"))espReceiver.openPort(options.value("esp-port"));else espReceiver.restore();
    });
    auto inspect=[&]{
        QJsonArray items;
        std::function<void(QQuickItem*)> visit=[&](QQuickItem*item){
            if(!item->objectName().isEmpty())items.append(QJsonObject{{"name",item->objectName()},
                {"x",item->x()},{"y",item->y()},{"width",item->width()},{"height",item->height()}});
            for(auto*child:item->childItems())visit(child);
        };
        visit(window->contentItem());
        if(options.isSet("report")){
            QFile file(options.value("report"));
            if(file.open(QIODevice::WriteOnly))file.write(QJsonDocument(QJsonObject{
                {"mode",radio.mode()},{"status",radio.status()},{"running",radio.running()},
                {"frequency",radio.frequency()},{"peak_frequency",radio.peakFrequency()},
                {"peak_dbfs",radio.peakPower()},{"messages",radio.messages()},
                {"located",radio.located()},{"aircraft",QJsonArray::fromVariantList(radio.aircraft())},
                {"radio",QJsonObject::fromVariantMap(radio.snapshot())},{"radio_recording",QJsonObject::fromVariantMap(radio.recording())},
                {"radio_decoded",QJsonArray::fromVariantList(radio.decoded())},{"radio_signals",QJsonArray::fromVariantList(radio.findSignals())},
                {"scanner_status",scanner.status()},{"scanner_task",scanner.task()},{"audio_status",audio.status()},{"bookmarks",bookmarks.items().size()},
                {"drone_scan_active",droneScanner.active()},{"drone_scan_status",droneScanner.status()},
                {"drone_ids",droneLog.total()},{"drone_log_error",droneLog.error()},
                {"esp_connected",espReceiver.connected()},{"esp_ready",espReceiver.ready()},{"esp_status",espReceiver.status()},{"esp_reports",espReceiver.reports()},
                {"esp_sdr_available",espSdr.available()},{"esp_sdr_running",espSdr.running()},{"esp_sdr_status",espSdr.status()},
                {"esp_sdr_frames",qint64(espSdr.frames())},{"esp_sdr_coverage",espSdr.coverage()},{"esp_sdr_crc_errors",qint64(espSdr.crcErrors())},{"esp_sdr_lost_frames",qint64(espSdr.lostFrames())},
                {"esp_sdr",QJsonObject::fromVariantMap(espSdr.snapshot())},{"esp_sdr_frequency",espSdr.frequency()},{"esp_sdr_snapshot",espSdr.savedCapture()},{"esp_sdr_firmware",espSdr.firmware()},
                {"capture_active",packetCapture.active()},{"capture_status",packetCapture.status()},{"capture_frequency",packetCapture.frequency()},
                {"capture_files",packetCapture.captureCount()},{"capture_bytes",packetCapture.usedBytes()},
                {"assistant_configured",assistant.configured()},{"assistant_status",assistant.status()},{"assistant_messages",QJsonArray::fromVariantList(assistant.messages())},
                {"assistant_cost",assistant.sessionCost()},{"qml_warnings",warnings},{"items",items}}).toJson());
        }
        if(options.isSet("grab")&&!window->grabWindow().save(options.value("grab")))++warnings;
        if(check){
            const auto plots=window->findChildren<SpectrumPlot*>();
            const auto maps=window->findChildren<AircraftMap*>();
            if(!options.isSet("drones")&&!options.isSet("packets")&&!captureRequested&&plots.isEmpty()&&maps.isEmpty())++warnings;
            if(options.isSet("esp-spectrum")&&(plots.size()!=1||plots.first()->role()!="esp"))++warnings;
            if((options.isSet("packets")||captureRequested)&&!window->findChild<QObject*>("packetCaptureView"))++warnings;
            for(auto*map:maps)if(map->width()<100||map->height()<100)++warnings;
            if(options.isSet("drones")&&!window->findChild<QObject*>("droneLookup"))++warnings;
            if(options.isSet("check-fixture")){
                const auto*list=window->findChild<QObject*>("droneIdList");
                if(!list||list->property("count").toInt()!=8)++warnings;
            }
            for(auto*plot:plots)if(plot->width()<100||plot->height()<100)++warnings;
            app.exit(warnings?3:0);
        }
    };
    const int capture=std::clamp(options.value("capture-delay").toInt(),1,3600)*1000;
    QTimer::singleShot(capture,&app,inspect);
    if(!check&&options.isSet("esp-snapshot-after"))QTimer::singleShot(std::clamp(options.value("esp-snapshot-after").toInt(),1,3600)*1000,&espSdr,&EspSpectrum::captureSnapshot);
    if(options.isSet("quit-after"))QTimer::singleShot(std::clamp(options.value("quit-after").toInt(),1,3600)*1000,&app,&QCoreApplication::quit);
    return app.exec();
}
