// SPDX-License-Identifier: LGPL-3.0-or-later
#include "receiver.h"
#include "plots.h"
#include "ble_scanner.h"
#include "drone_log.h"
#include "aircraft_map.h"
#include "map_settings.h"
#include "packet_capture.h"
#include "serial_receiver.h"
#include "esp_spectrum.h"
#include "esp_plot.h"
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
    options.setApplicationDescription("QindaTK aircraft and radio spectrum observatory");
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
    options.addOption({"spectrum","Start with a spectrum centered at MHz","MHz"});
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
    qmlRegisterType<RadioPlot>("QindaSDR",1,0,"RadioPlot");
    qmlRegisterType<AircraftMap>("QindaSDR",1,0,"AircraftMap");
    qmlRegisterType<EspPlot>("QindaSDR",1,0,"EspPlot");
    qmlRegisterUncreatableType<EspSpectrum>("QindaSDR",1,0,"EspReceiver","Application-owned ESP receiver");
    qmlRegisterUncreatableType<MapSettings>("QindaSDR",1,0,"MapSettings","Application-owned settings");
    qmlRegisterUncreatableType<Receiver>("QindaSDR",1,0,"Receiver","Application-owned receiver");
    Receiver radio;
    QTemporaryDir captureTestDir;
    PacketCapture packetCapture(&radio,check?captureTestDir.path():QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)+"/captures");
    MapSettings mapSettings(check);
    if(options.isSet("receiver-location")) {
        const auto parts=options.value("receiver-location").split(',');bool latOk=false,lonOk=false;
        const double lat=parts.value(0).toDouble(&latOk),lon=parts.value(1).toDouble(&lonOk);
        if(parts.size()!=2||!latOk||!lonOk||!mapSettings.setLocation(lat,lon,options.value("receiver-label")))return 2;
    }
    DroneLog droneLog(check?":memory:":QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)+"/drone-ids.sqlite3");
    BleScanner droneScanner;
    SerialReceiver espReceiver;
    EspSpectrum espSdr(&espReceiver);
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
    if(options.isSet("sky"))radio.sky(false);
    if(options.isSet("spectrum")) {
        bool ok=false;double mhz=options.value("spectrum").toDouble(&ok);
        if(!ok||mhz<24||mhz>1766){std::fprintf(stderr,"Frequency must be between 24 and 1766 MHz\n");return 2;}
        radio.tune(mhz,false);
    }
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("radio",&radio);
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
    int warnings=0;
    QObject::connect(&engine,&QQmlEngine::warnings,&app,[&](const QList<QQmlError>&errors){warnings+=errors.size();});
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
        else QTimer::singleShot(150,&radio,&Receiver::start);
    }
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
                {"drone_scan_active",droneScanner.active()},{"drone_scan_status",droneScanner.status()},
                {"drone_ids",droneLog.total()},{"drone_log_error",droneLog.error()},
                {"esp_connected",espReceiver.connected()},{"esp_ready",espReceiver.ready()},{"esp_status",espReceiver.status()},{"esp_reports",espReceiver.reports()},
                {"esp_sdr_available",espSdr.available()},{"esp_sdr_running",espSdr.running()},{"esp_sdr_status",espSdr.status()},
                {"esp_sdr_frames",qint64(espSdr.frames())},{"esp_sdr_coverage",espSdr.coverage()},{"esp_sdr_crc_errors",qint64(espSdr.crcErrors())},{"esp_sdr_lost_frames",qint64(espSdr.lostFrames())},
                {"esp_sdr_frequency",espSdr.frequency()},{"esp_sdr_snapshot",espSdr.savedCapture()},{"esp_sdr_firmware",espSdr.firmware()},
                {"capture_active",packetCapture.active()},{"capture_status",packetCapture.status()},{"capture_frequency",packetCapture.frequency()},
                {"capture_files",packetCapture.captureCount()},{"capture_bytes",packetCapture.usedBytes()},
                {"qml_warnings",warnings},{"items",items}}).toJson());
        }
        if(options.isSet("grab")&&!window->grabWindow().save(options.value("grab")))++warnings;
        if(check){
            auto plots=window->findChildren<RadioPlot*>();
            const auto maps=window->findChildren<AircraftMap*>();
            if(!options.isSet("drones")&&!options.isSet("packets")&&!options.isSet("esp-spectrum")&&!captureRequested&&plots.isEmpty()&&maps.isEmpty())++warnings;
            if(options.isSet("esp-spectrum")){const auto espPlots=window->findChildren<EspPlot*>();if(espPlots.size()!=1||espPlots.first()->width()<100||espPlots.first()->height()<100)++warnings;}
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
