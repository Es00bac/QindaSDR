// SPDX-License-Identifier: LGPL-3.0-or-later
#include "serial_receiver.h"
#include <QSerialPortInfo>
#include <QSettings>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDateTime>
#include <QFileInfo>
SerialReceiver::SerialReceiver(QObject*parent):EspLink(parent){
    connect(&m_port,&QSerialPort::readyRead,this,&SerialReceiver::read);
    connect(&m_port,&QSerialPort::errorOccurred,this,[this](QSerialPort::SerialPortError error){
        if(error==QSerialPort::NoError||error==QSerialPort::NotOpenError)return;
        m_status="Serial receiver: "+m_port.errorString();m_ready=false;
        if(error==QSerialPort::ResourceError||error==QSerialPort::DeviceNotFoundError){emit portClosing();m_port.close();}
        emit changed();
    });
    m_timer.setInterval(5000);m_timer.start();
    connect(&m_timer,&QTimer::timeout,this,[this]{
        refreshPorts();
        if(m_reconnect&&!connected()&&!m_serial.isEmpty()){
            for(const auto&info:QSerialPortInfo::availablePorts())if(info.serialNumber()==m_serial){openPort(info.systemLocation());break;}
        }
        if(m_ready&&QDateTime::currentMSecsSinceEpoch()-m_lastMessage>75000){m_ready=false;m_status="Serial port open · waiting for fresh receiver reports";emit changed();}
    });
    refreshPorts();
}
void SerialReceiver::refreshPorts(){
    QVariantList ports;
    for(const auto&info:QSerialPortInfo::availablePorts()){
        if(!info.hasVendorIdentifier())continue; // Do not probe placeholder motherboard UARTs.
        ports.append(QVariantMap{{"path",info.systemLocation()},{"serial",info.serialNumber()},
            {"label",info.portName()+" · "+info.description()}});
    }
    if(ports!=m_ports){m_ports=ports;emit changed();}
}
void SerialReceiver::openPort(const QString&path){
    const auto canonical=QFileInfo(path).canonicalFilePath();
    const auto device=canonical.isEmpty()?path:canonical;
    bool found=false;QString serial;
    for(const auto&info:QSerialPortInfo::availablePorts())if(info.systemLocation()==device&&info.hasVendorIdentifier()){found=true;serial=info.serialNumber();break;}
    if(!found){m_status="Selected USB serial port is not present";emit changed();return;}
    if(m_port.isOpen()){emit portClosing();m_port.close();}
    m_sdrMode=false;m_path=device;m_serial=serial;m_buffer.clear();m_ready=false;m_port.setPortName(device);
    m_port.setBaudRate(115200);m_port.setDataBits(QSerialPort::Data8);m_port.setParity(QSerialPort::NoParity);m_port.setStopBits(QSerialPort::OneStop);m_port.setFlowControl(QSerialPort::NoFlowControl);
    m_port.setReadBufferSize(262144);
    if(!m_port.open(QIODevice::ReadWrite)){m_status="Cannot open serial receiver: "+m_port.errorString();emit changed();return;}
    m_port.setDataTerminalReady(false);m_port.setRequestToSend(false);
    m_reconnect=true;m_status="Serial port open at 115200 · awaiting Remote ID JSON";
    QSettings s;s.setValue("esp/port",m_path);s.setValue("esp/serial",m_serial);s.setValue("esp/autoConnect",true);
    emit changed();emit portOpened();
}
void SerialReceiver::disconnectPort(){emit portClosing();m_reconnect=false;m_ready=false;m_port.close();m_buffer.clear();QSettings().setValue("esp/autoConnect",false);m_status="ESP32 serial receiver disconnected";emit changed();}
bool SerialReceiver::writeBytes(const QByteArray&data){if(!m_port.isOpen()||m_port.bytesToWrite()>=65536)return false;const bool ok=m_port.write(data)==data.size();m_port.flush();return ok;}
void SerialReceiver::setSdrMode(bool enabled){m_sdrMode=enabled;m_ready=false;m_buffer.clear();if(enabled)m_status="ESP-SDR raw I/Q firmware connected · ESP32 Remote ID decoding is inactive";emit changed();}
void SerialReceiver::restore(){
    QSettings s;if(!s.value("esp/autoConnect",false).toBool())return;
    m_serial=s.value("esp/serial").toString();
    // Reconnect only a previously selected physical serial identity, never whichever
    // unrelated device happens to acquire an old ttyUSB number.
    if(m_serial.isEmpty())return;
    m_reconnect=true;for(const auto&info:QSerialPortInfo::availablePorts())if(info.serialNumber()==m_serial){openPort(info.systemLocation());break;}
}
void SerialReceiver::read(){
    const auto data=m_port.readAll();emit bytesReceived(data);
    if(m_sdrMode)return;
    m_buffer.append(data);
    if(m_buffer.size()>65536){m_buffer.clear();m_status="Discarded oversized serial input · awaiting receiver JSON";emit changed();return;}
    int newline;
    while((newline=m_buffer.indexOf('\n'))>=0){
        auto line=m_buffer.left(newline).trimmed();m_buffer.remove(0,newline+1);if(line.size()>8192)continue;
        const auto document=QJsonDocument::fromJson(line);if(!document.isObject())continue;
        auto o=document.object();const QString type=o.value("type").toString();
        const auto reports=RemoteId::decodeSerialLine(line);
        const bool heartbeat=(type=="hb"&&o.contains("up"))||(type=="status"&&o.value("msg").toString().contains("scanning",Qt::CaseInsensitive));
        if(!reports.isEmpty()||heartbeat){
            m_ready=true;m_lastMessage=QDateTime::currentMSecsSinceEpoch();m_status="ESP32 receiver reporting over "+m_path;
            if(o.value("firmware").toString().startsWith("QindaSDR-"))
                m_status=o.value("msg").toString()+QString(" · Wi-Fi frames %1 · BLE adverts %2 · dropped IDs %3")
                    .arg(o.value("wifi_frames").toVariant().toULongLong()).arg(o.value("ble_adverts").toVariant().toULongLong()).arg(o.value("dropped").toVariant().toULongLong());
        }
        for(const auto&report:reports){++m_reports;emit identityReceived(report.identity,report.address,report.rssi,m_lastMessage,report.source);}
        if(!reports.isEmpty()||heartbeat)emit changed();
    }
}
