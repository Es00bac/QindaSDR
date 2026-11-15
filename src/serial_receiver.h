// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include "remote_id.h"
#include <QObject>
#include <QSerialPort>
#include <QTimer>
#include <QVariantList>
// The byte link an ESP-SDR session runs over. The serial port implements it;
// ctest substitutes a simulated firmware.
class EspLink:public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual bool writeBytes(const QByteArray&data)=0;
    virtual void disconnectPort()=0;
    virtual void setSdrMode(bool enabled)=0;
signals:
    void portOpened();
    void portClosing();
    void bytesReceived(const QByteArray&data);
};
class SerialReceiver:public EspLink {
    Q_OBJECT
    Q_PROPERTY(QVariantList ports READ ports NOTIFY changed)
    Q_PROPERTY(bool connected READ connected NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString port READ port NOTIFY changed)
    Q_PROPERTY(qint64 reports READ reports NOTIFY changed)
public:
    explicit SerialReceiver(QObject*parent=nullptr);
    QVariantList ports()const{return m_ports;}
    bool connected()const{return m_port.isOpen();}
    bool ready()const{return m_ready;}
    QString status()const{return m_status;}
    QString port()const{return m_path;}
    qint64 reports()const{return m_reports;}
    Q_INVOKABLE void refreshPorts();
    Q_INVOKABLE void openPort(const QString&path);
    Q_INVOKABLE void disconnectPort()override;
    void restore();
    bool writeBytes(const QByteArray&data)override;
    void setSdrMode(bool enabled)override;
signals:
    void changed();
    void identityReceived(const RemoteId::Identity&id,const QString&address,int rssi,qint64 timeMs,const QString&source);
private:
    void read();
    QSerialPort m_port;
    QTimer m_timer;
    QVariantList m_ports;
    QByteArray m_buffer;
    QString m_path,m_serial,m_status="No ESP32 serial receiver connected";
    bool m_ready=false,m_reconnect=false;
    bool m_sdrMode=false;
    qint64 m_reports=0,m_lastMessage=0;
};
