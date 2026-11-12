// SPDX-License-Identifier: LGPL-3.0-or-later
#include "ble_scanner.h"
#include <QCoreApplication>
#include <QDBusMetaType>
#include <QDBusContext>
#include <QElapsedTimer>
#include <QThread>
#include <QTemporaryDir>
#include <cstdio>
static const QString adapterPath="/org/bluez/hci0", devicePath=adapterPath+"/dev_00_11_22_33_44_55";
static QByteArray frame(){
    QByteArray out(27,0);out[0]=0x0d;out[1]=1;out[2]=2;out[3]=0x12;
    out.replace(4,12,"TEST-DRONE-1");return out;
}
class Adapter:public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface","org.bluez.Adapter1")
public:
    int starts=0,stops=0;
    QVariantMap filter;
public slots:
    void SetDiscoveryFilter(const QVariantMap&value){filter=value;}
    void StartDiscovery(){++starts;}
    void StopDiscovery(){++stops;}
};
class Manager:public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface","org.freedesktop.DBus.ObjectManager")
public slots:
    BluezObjects GetManagedObjects(){
        return {{QDBusObjectPath(adapterPath),{{"org.bluez.Adapter1",{{"Powered",true}}}}},
            {QDBusObjectPath(devicePath),{{"org.bluez.Device1",{{"Address","00:11:22:33:44:55"},{"RSSI",qint16(-60)},
                {"ServiceData",QVariantMap{{RemoteId::serviceUuid,frame()}}}}}}}};
    }
};
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    QTemporaryDir settings;qputenv("XDG_CONFIG_HOME",settings.path().toUtf8());
    app.setOrganizationName("QindaSDRTests");app.setApplicationName("Bluetooth");
    qDBusRegisterMetaType<BluezInterfaces>();qDBusRegisterMetaType<BluezObjects>();
    auto server=QDBusConnection::connectToBus(QDBusConnection::SessionBus,"fake-bluez");
    Manager manager;Adapter adapter;
    if(!server.registerService("org.bluez")||!server.registerObject("/",&manager,QDBusConnection::ExportAllSlots)
        ||!server.registerObject(adapterPath,&adapter,QDBusConnection::ExportAllSlots))return 2;
    auto bus=QDBusConnection::sessionBus();BleScanner scanner(bus);
    int failures=0,received=0;
    auto require=[&](bool ok,const char*message){if(!ok){++failures;std::fprintf(stderr,"FAIL: %s\n",message);}};
    auto spin=[](int ms){QElapsedTimer t;t.start();while(t.elapsed()<ms){QCoreApplication::processEvents();QThread::msleep(2);}};
    QObject::connect(&scanner,&BleScanner::identityReceived,&app,[&](const RemoteId::Identity&id,const QString&address,int rssi,qint64 stamp){
        ++received;require(id.value=="TEST-DRONE-1"&&address=="00:11:22:33:44:55"&&rssi==-60&&stamp>0,"live D-Bus identity fields");
    });
    scanner.setEnabled(true);spin(150);
    require(scanner.active()&&adapter.starts==1,"own a BlueZ discovery session");
    require(adapter.filter.value("Transport")=="le"&&adapter.filter.value("DuplicateData").toBool(),"LE filter and duplicate reports");
    require(received==0,"cached service data is never logged as a new sighting");
    auto send=[&](QVariantMap changes){
        auto msg=QDBusMessage::createSignal(devicePath,"org.freedesktop.DBus.Properties","PropertiesChanged");
        msg.setArguments({"org.bluez.Device1",changes,QStringList{}});server.send(msg);spin(80);
    };
    send({{"RSSI",qint16(-60)}});require(received==0,"RSSI-only updates must not replay a cached ID");
    send({{"ServiceData",QVariantMap{{"other-uuid",frame()}}}});require(received==0,"unrelated Bluetooth devices ignored");
    send({{"ServiceData",QVariantMap{{RemoteId::serviceUuid,frame()}}}});require(received==1,"decode live service data");
    scanner.setEnabled(false);spin(50);
    require(!scanner.active()&&adapter.stops==1,"release only our scan session");
    send({{"ServiceData",QVariantMap{{RemoteId::serviceUuid,frame()}}}});require(received==1,"stopped scanner must not collect other clients' discoveries");
    scanner.setEnabled(true);scanner.setEnabled(false);spin(150);
    require(!scanner.active(),"cancel an in-flight scan start");
    scanner.setEnabled(true);scanner.setEnabled(false);scanner.setEnabled(true);spin(200);
    require(scanner.active()&&adapter.starts==2,"serialize rapid stop and restart");
    scanner.setEnabled(false);spin(50);
    require(adapter.stops==2,"rapid toggles do not leak owned scan sessions");
    std::printf("Bluetooth integration: %s\n",failures?"FAILED":"passed");return failures?1:0;
}
#include "ble_test.moc"
