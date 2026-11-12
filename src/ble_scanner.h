// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include "remote_id.h"
#include <QObject>
#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QDBusMessage>
#include <QVariantMap>
#include <QTimer>
#include <functional>
using BluezInterfaces=QMap<QString,QVariantMap>;
using BluezObjects=QMap<QDBusObjectPath,BluezInterfaces>;
Q_DECLARE_METATYPE(BluezInterfaces)
Q_DECLARE_METATYPE(BluezObjects)
Q_DECLARE_METATYPE(RemoteId::Identity)
class BleScanner:public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled NOTIFY changed)
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString adapter READ adapter NOTIFY changed)
    Q_PROPERTY(qint64 packets READ packets NOTIFY changed)
public:
    explicit BleScanner(QDBusConnection bus=QDBusConnection::systemBus(),QObject*parent=nullptr);
    ~BleScanner()override;
    bool enabled()const{return m_enabled;}
    bool active()const{return m_active;}
    QString status()const{return m_status;}
    QString adapter()const{return m_adapter;}
    qint64 packets()const{return m_packets;}
    Q_INVOKABLE void setEnabled(bool enabled);
signals:
    void changed();
    void identityReceived(const RemoteId::Identity&id,const QString&address,int rssi,qint64 timeMs);
private slots:
    void propertiesChanged(const QString&interface,const QVariantMap&changes,const QStringList&invalidated,const QDBusMessage&message);
    void interfacesAdded(const QDBusObjectPath&path,const BluezInterfaces&interfaces);
    void interfacesRemoved(const QDBusObjectPath&path,const QStringList&interfaces);
    void serviceChanged(const QString&name,const QString&oldOwner,const QString&newOwner);
private:
    void begin();
    void stop();
    void consume(const QString&path,const QVariantMap&properties);
    void call(const QString&path,const QString&method,const QVariantList&arguments,std::function<void(QDBusMessage)>done,const QString&interface="org.bluez.Adapter1");
    QDBusConnection m_bus;
    QTimer m_retry;
    bool m_enabled=false,m_active=false,m_starting=false,m_owned=false;
    bool m_restartWhenIdle=false;
    int m_pending=0;
    quint64 m_generation=0;
    QString m_adapter,m_status="Bluetooth Remote ID scanning is stopped";
    QHash<QString,QVariantMap>m_devices;
    qint64 m_packets=0;
};
