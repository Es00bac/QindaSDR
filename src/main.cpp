// SPDX-License-Identifier: LGPL-3.0-or-later
#include "receiver.h"
#include "plots.h"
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
    options.addOption({"spectrum","Start with a spectrum centered at MHz","MHz"});
    options.addOption({"grab","Save an application screenshot","path"});
    options.addOption({"capture-delay","Seconds before screenshot/report","seconds","2"});
    options.addOption({"quit-after","Close after this many seconds (hardware verification)","seconds"});
    options.addOption({"report","Write receiver state and item geometry as JSON","path"});
    options.addOption({"size","Window size for layout verification, WIDTHxHEIGHT","size"});
    options.process(app);
    const bool check=options.isSet("check");
    QLockFile lock(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation)+"/qindasdr.lock");
    if(!check&&!lock.tryLock(0)) {std::fprintf(stderr,"QindaSDR is already running. Use its window to switch modes.\n");return 1;}
    qmlRegisterType<RadioPlot>("QindaSDR",1,0,"RadioPlot");
    qmlRegisterUncreatableType<Receiver>("QindaSDR",1,0,"Receiver","Application-owned receiver");
    Receiver radio;
    if(options.isSet("sky"))radio.sky(false);
    if(options.isSet("spectrum")) {
        bool ok=false;double mhz=options.value("spectrum").toDouble(&ok);
        if(!ok||mhz<24||mhz>1766){std::fprintf(stderr,"Frequency must be between 24 and 1766 MHz\n");return 2;}
        radio.tune(mhz,false);
    }
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("radio",&radio);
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
    if(!check)QTimer::singleShot(150,&radio,&Receiver::start);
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
                {"qml_warnings",warnings},{"items",items}}).toJson());
        }
        if(options.isSet("grab")&&!window->grabWindow().save(options.value("grab")))++warnings;
        if(check){
            auto plots=window->findChildren<RadioPlot*>();
            if(plots.isEmpty())++warnings;
            for(auto*plot:plots)if(plot->width()<100||plot->height()<100)++warnings;
            app.exit(warnings?3:0);
        }
    };
    const int capture=std::clamp(options.value("capture-delay").toInt(),1,3600)*1000;
    QTimer::singleShot(capture,&app,inspect);
    if(options.isSet("quit-after"))QTimer::singleShot(std::clamp(options.value("quit-after").toInt(),1,3600)*1000,&app,&QCoreApplication::quit);
    return app.exec();
}
