// SPDX-License-Identifier: LGPL-3.0-or-later
#include "remote_id.h"
#include <QUuid>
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
}
