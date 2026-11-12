// SPDX-License-Identifier: LGPL-3.0-or-later
#include "ble_scanner.h"
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusArgument>
#include <QDBusServiceWatcher>
#include <QDateTime>
#include <QSettings>
BleScanner::BleScanner(QDBusConnection bus,QObject*parent):QObject(parent),m_bus(bus) {
    qDBusRegisterMetaType<BluezInterfaces>();qDBusRegisterMetaType<BluezObjects>();
    m_bus.connect("org.bluez","","org.freedesktop.DBus.Properties","PropertiesChanged",this,
        SLOT(propertiesChanged(QString,QVariantMap,QStringList,QDBusMessage)));
    m_bus.connect("org.bluez","/","org.freedesktop.DBus.ObjectManager","InterfacesAdded",this,
        SLOT(interfacesAdded(QDBusObjectPath,BluezInterfaces)));
    m_bus.connect("org.bluez","/","org.freedesktop.DBus.ObjectManager","InterfacesRemoved",this,
        SLOT(interfacesRemoved(QDBusObjectPath,QStringList)));
    auto*watcher=new QDBusServiceWatcher("org.bluez",m_bus,QDBusServiceWatcher::WatchForOwnerChange,this);
    connect(watcher,&QDBusServiceWatcher::serviceOwnerChanged,this,&BleScanner::serviceChanged);
    m_retry.setInterval(15000);
    connect(&m_retry,&QTimer::timeout,this,[this]{if(m_enabled&&!m_active&&!m_starting)begin();});
    m_retry.start();
}
BleScanner::~BleScanner(){m_enabled=false;stop();}
void BleScanner::call(const QString&path,const QString&method,const QVariantList&args,std::function<void(QDBusMessage)>done,const QString&interface){
    auto message=QDBusMessage::createMethodCall("org.bluez",path,interface,method);
    message.setArguments(args);
    ++m_pending;
    auto*watcher=new QDBusPendingCallWatcher(m_bus.asyncCall(message,4000),this);
    connect(watcher,&QDBusPendingCallWatcher::finished,this,[this,watcher,done]{
        done(watcher->reply());watcher->deleteLater();--m_pending;
        if(m_pending==0&&m_restartWhenIdle&&m_enabled){m_restartWhenIdle=false;begin();}
    });
}
void BleScanner::setEnabled(bool enabled){
    if(enabled==m_enabled)return;
    m_enabled=enabled;QSettings().setValue("droneScanEnabled",enabled);
    if(enabled)begin();else stop();emit changed();
}
void BleScanner::stop(){
    ++m_generation;m_starting=false;m_restartWhenIdle=false;
    if(m_owned&&!m_adapter.isEmpty()) {
        auto message=QDBusMessage::createMethodCall("org.bluez",m_adapter,"org.bluez.Adapter1","StopDiscovery");
        m_bus.call(message,QDBus::Block,1500);
    }
    m_owned=false;m_active=false;m_devices.clear();
    m_status="Bluetooth Remote ID scanning is stopped";emit changed();
}
void BleScanner::begin(){
    if(!m_enabled||m_starting||m_active)return;
    if(m_pending>0){m_restartWhenIdle=true;return;}
    m_starting=true;m_status="Looking for a powered Bluetooth adapter…";emit changed();
    const auto generation=++m_generation;
    call("/","GetManagedObjects",{},[this,generation](const QDBusMessage&message){
        const QDBusReply<BluezObjects>reply(message);
        if(generation!=m_generation||!m_enabled)return;
        auto failed=[this](const QString&reason){m_starting=false;m_status=reason+" · retrying automatically";emit changed();};
        if(!reply.isValid()){failed("Bluetooth unavailable: "+reply.error().message());return;}
        m_adapter.clear();m_devices.clear();
        const auto objects=reply.value();
        for(auto it=objects.begin();it!=objects.end();++it) {
            if(it.value().contains("org.bluez.Adapter1")&&it.value().value("org.bluez.Adapter1").value("Powered").toBool()&&m_adapter.isEmpty())m_adapter=it.key().path();
            // Bootstrap only address/RSSI, never treat BlueZ's cached ServiceData as a new encounter.
            if(it.value().contains("org.bluez.Device1")) {
                const auto p=it.value().value("org.bluez.Device1");
                m_devices[it.key().path()]={{"Address",p.value("Address")},{"RSSI",p.value("RSSI")}};
            }
        }
        if(m_adapter.isEmpty()){failed("No powered Bluetooth adapter · turn Bluetooth on");return;}
        // Service Data does not require a separate advertised UUID list. Match the
        // exact 0xFFFA service in consume() instead of excluding such transmitters.
        const QVariantMap filter={{"Transport","le"},{"DuplicateData",true},{"Pattern",QString{}}};
        const QString adapter=m_adapter;
        call(adapter,"SetDiscoveryFilter",{filter},[this,generation,adapter](const QDBusMessage&filterReply){
            if(generation!=m_generation||!m_enabled)return;
            if(filterReply.type()==QDBusMessage::ErrorMessage){m_starting=false;m_status="Bluetooth filter failed: "+filterReply.errorMessage();emit changed();return;}
            call(adapter,"StartDiscovery",{},[this,generation,adapter](const QDBusMessage&startReply){
                if(generation!=m_generation||!m_enabled) {
                    // A successful in-flight start still owns a session and must release it.
                    if(startReply.type()!=QDBusMessage::ErrorMessage)call(adapter,"StopDiscovery",{},[](auto){});
                    return;
                }
                m_starting=false;m_active=startReply.type()!=QDBusMessage::ErrorMessage;m_owned=m_active;
                m_status=m_active?"Listening for Bluetooth Remote ID · logging automatically"
                    :"Bluetooth scan failed: "+startReply.errorMessage()+" · retrying automatically";
                emit changed();
            });
        });
    },"org.freedesktop.DBus.ObjectManager");
}
void BleScanner::consume(const QString&path,const QVariantMap&properties){
    if(!m_active||!path.startsWith(m_adapter+"/"))return;
    auto&known=m_devices[path];
    for(const auto*key:{"Address","RSSI"})if(properties.contains(key))known[key]=properties.value(key);
    if(!properties.contains("ServiceData"))return;
    const auto services=qdbus_cast<QVariantMap>(properties.value("ServiceData"));
    for(auto it=services.begin();it!=services.end();++it) {
        if(it.key().compare(RemoteId::serviceUuid,Qt::CaseInsensitive)!=0)continue;
        const auto ids=RemoteId::decodeServiceData(qdbus_cast<QByteArray>(it.value()));
        if(ids.isEmpty())continue;
        ++m_packets;
        const int rssi=known.contains("RSSI")&&known.value("RSSI").isValid()?known.value("RSSI").toInt():-127;
        for(const auto&id:ids)emit identityReceived(id,known.value("Address").toString(),rssi,QDateTime::currentMSecsSinceEpoch());
        emit changed();
    }
}
void BleScanner::propertiesChanged(const QString&interface,const QVariantMap&changes,const QStringList&invalidated,const QDBusMessage&message){
    if(interface=="org.bluez.Device1") {
        for(const auto&key:invalidated)m_devices[message.path()].remove(key);
        consume(message.path(),changes);
    }
    if(interface=="org.bluez.Adapter1"&&message.path()==m_adapter) {
        if((changes.contains("Powered")&&!changes.value("Powered").toBool())
            ||(m_active&&changes.contains("Discovering")&&!changes.value("Discovering").toBool())){
            ++m_generation;m_active=false;m_owned=false;m_starting=false;
            m_status="Bluetooth scanning interrupted · retrying automatically";emit changed();
        }
    }
}
void BleScanner::interfacesAdded(const QDBusObjectPath&path,const BluezInterfaces&interfaces){
    if(interfaces.contains("org.bluez.Device1"))consume(path.path(),interfaces.value("org.bluez.Device1"));
    if(interfaces.contains("org.bluez.Adapter1")&&m_enabled&&!m_active)begin();
}
void BleScanner::interfacesRemoved(const QDBusObjectPath&path,const QStringList&interfaces){
    if(interfaces.contains("org.bluez.Device1"))m_devices.remove(path.path());
    if(path.path()==m_adapter&&interfaces.contains("org.bluez.Adapter1")){
        ++m_generation;m_active=false;m_owned=false;m_starting=false;m_adapter.clear();
        m_status="Bluetooth adapter removed · waiting for reconnection";emit changed();
    }
}
void BleScanner::serviceChanged(const QString&,const QString&,const QString&newOwner){
    ++m_generation;m_active=false;m_owned=false;m_starting=false;m_devices.clear();
    m_status="Bluetooth service unavailable · waiting for reconnection";emit changed();
    if(!newOwner.isEmpty()&&m_enabled)begin();
}
