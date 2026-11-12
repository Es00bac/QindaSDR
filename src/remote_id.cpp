// SPDX-License-Identifier: LGPL-3.0-or-later
#include "remote_id.h"
#include <QUuid>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QRegularExpression>
namespace RemoteId {
static QVector<Identity> basic(const QByteArray &message) {
    if(message.size()!=25)return {};
    const auto header=quint8(message[0]);
    // OpenDroneID protocol versions 1 and 2, Basic ID message type 0.
    if((header>>4)!=0 || (header&15)<1 || (header&15)>2)return {};
    Identity id;
    id.type=quint8(message[1])>>4;id.aircraftType=quint8(message[1])&15;
    id.version=header&15;id.raw=message;
    auto bytes=message.mid(2,20);
    if(id.type==1||id.type==2) {
        const int end=bytes.indexOf('\0');
        if(end>=0)bytes.truncate(end);
        if(bytes.isEmpty())return {};
        for(auto byte:bytes)if(quint8(byte)<32||quint8(byte)>126)return {};
        id.value=QString::fromLatin1(bytes).trimmed();
    } else if(id.type==3) {
        // UUID occupies the first 16 bytes; the remaining four are reserved.
        const auto uuid=QUuid::fromRfc4122(bytes.first(16));
        if(uuid.isNull())return {};
        id.value=uuid.toString(QUuid::WithoutBraces);
    } else if(id.type==4) {
        // Session IDs are binary and their first byte specifies the scheme.
        if(bytes[0]==0)return {};
        id.value=QString::fromLatin1(bytes.toHex().toUpper());
    } else return {};
    if(id.value.isEmpty())return {};
    return {id};
}
QVector<Identity> decodeServiceData(const QByteArray &data) {
    if(data.size()<3||quint8(data[0])!=0x0d)return {};
    const QByteArray payload=data.mid(2);
    if((quint8(payload[0])>>4)!=15)return basic(payload);
    const int version=quint8(payload[0])&15;
    if(payload.size()<3||version<1||version>2||quint8(payload[1])!=25)return {};
    const int count=quint8(payload[2]);
    if(count<1||count>9||payload.size()!=3+count*25)return {};
    QVector<Identity> result;
    for(int i=0;i<count;++i) {
        for(const auto&id:basic(payload.mid(3+i*25,25))) {
            bool duplicate=false;
            for(const auto&existing:result)if(existing.type==id.type&&existing.value==id.value)duplicate=true;
            if(!duplicate)result.append(id);
        }
    }
    return result;
}
QString typeName(int type) {
    switch(type){case 1:return "Serial number";case 2:return "CAA registration ID";
        case 3:return "UTM UUID";case 4:return "Session ID";default:return "Unknown";}
}
QString aircraftTypeName(int type) {
    const QStringList types={"Unspecified","Aeroplane","Helicopter / multirotor","Gyroplane",
        "Hybrid lift","Ornithopter","Glider","Kite","Free balloon","Captive balloon",
        "Airship","Free-fall / parachute","Rocket","Tethered aircraft","Ground obstacle","Other"};
    return types.value(type,"Unknown");
}
QVector<SerialReport> decodeSerialLine(const QByteArray&line){
    if(line.size()>8192)return {};
    const auto document=QJsonDocument::fromJson(line);if(!document.isObject())return {};
    const auto o=document.object();QJsonArray ids;QString source;
    if(o.value("type").toString()=="rid"){
        const auto src=o.value("src").toString();
        if(src=="wifi")source="ESP32 Wi-Fi beacon";
        else if(src=="nan")source="ESP32 Wi-Fi NAN";
        else if(src=="ble")source="ESP32 Bluetooth";
        else return {};
        ids=o.value("basic_id").toArray();
    }else if(!o.contains("type")&&o.contains("iface")&&o.contains("id_type")){
        const int iface=o.value("iface").toInt();
        const QStringList sources={"","ESP32 Wi-Fi beacon","ESP32 Wi-Fi NAN","ESP32 Bluetooth legacy","ESP32 Bluetooth extended"};
        if(iface<1||iface>4)return {};
        source=sources[iface];ids.append(QJsonObject{{"uas_id",o.value("id")},{"id_type",o.value("id_type")},{"ua_type",o.value("ua_type")}});
    }else return {}; // Historical `log` replies are not live observations.
    const QString address=o.value("mac").toString().toUpper();
    static const QRegularExpression mac("^[0-9A-F]{2}(?::[0-9A-F]{2}){5}$");
    if(!mac.match(address).hasMatch())return {};
    const int rssi=o.value("rssi").toInt(-127);if(rssi < -127 || rssi > 20)return {};
    QVector<SerialReport>reports;
    for(const auto&value:ids){
        auto obj=value.toObject();Identity id;
        id.type=obj.value("id_type").toInt(-1);id.aircraftType=obj.value("ua_type").toInt(-1);id.version=o.value("proto").toInt(-1);
        id.value=obj.value("uas_id").toString().trimmed();
        if(id.type<1||id.type>4||id.aircraftType<0||id.aircraftType>15||id.value.isEmpty())continue;
        if(id.type==1||id.type==2){
            if(id.value.size()>20)continue;bool valid=true;
            for(const auto c:id.value)if(c.unicode()<32||c.unicode()>126)valid=false;
            if(!valid)continue;
        }else{
            QString hex=id.value;if(hex.startsWith("0x",Qt::CaseInsensitive))hex.remove(0,2);
            hex.remove('-');
            if(!QRegularExpression("^[0-9a-fA-F]{32,40}$").match(hex).hasMatch()||hex.size()%2)continue;
            const auto bytes=QByteArray::fromHex(hex.toLatin1());
            if(id.type==3){const auto uuid=QUuid::fromRfc4122(bytes.first(16));if(uuid.isNull())continue;id.value=uuid.toString(QUuid::WithoutBraces);}
            else id.value=hex.toUpper();
        }
        bool duplicate=false;for(const auto&r:reports)if(r.identity.type==id.type&&r.identity.value==id.value)duplicate=true;
        if(!duplicate)reports.append({id,address,source,rssi});
    }
    return reports;
}
}
