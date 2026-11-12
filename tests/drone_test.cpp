// SPDX-License-Identifier: LGPL-3.0-or-later
#include "remote_id.h"
#include "drone_log.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QUuid>
#include <cstdio>
QByteArray basicId(int type,const QByteArray&value){
    QByteArray msg(25,0);msg[0]=2;msg[1]=char((type<<4)|2);
    for(int i=0;i<std::min(20,int(value.size()));++i)msg[2+i]=value[i];return msg;
}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);int failures=0;
    auto require=[&](bool ok,const char*text){if(!ok){++failures;std::fprintf(stderr,"FAIL: %s\n",text);}};
    const auto msg=basicId(1,"TEST-SERIAL-000001");
    const QByteArray prefix=QByteArray::fromHex("0d07");
    auto ids=RemoteId::decodeServiceData(prefix+msg);
    require(ids.size()==1&&ids[0].value=="TEST-SERIAL-000001"&&ids[0].type==1&&ids[0].aircraftType==2,"Bluetooth Basic ID layout");
    auto reg=RemoteId::decodeServiceData(prefix+basicId(2,"TEST-REG"));
    require(reg.size()==1&&reg[0].type==2,"CAA registration is separate from serial");
    require(RemoteId::decodeServiceData(QByteArray::fromHex("0e07")+msg).isEmpty(),"wrong service application code");
    require(RemoteId::decodeServiceData(prefix+msg.first(24)).isEmpty(),"truncated single message");
    auto unsupported=msg;unsupported[0]=3;
    require(RemoteId::decodeServiceData(prefix+unsupported).isEmpty(),"unknown protocol version");
    unsupported=msg;unsupported[0]=0x12;
    require(RemoteId::decodeServiceData(prefix+unsupported).isEmpty(),"location must not become an identifier");
    require(RemoteId::decodeServiceData(prefix+basicId(0,"TEST")).isEmpty(),"no-ID type");
    require(RemoteId::decodeServiceData(prefix+basicId(1,QByteArray("BAD\x01",4))).isEmpty(),"control characters rejected");
    auto packed=prefix+QByteArray::fromHex("f21903")+msg+basicId(2,"TEST-REG")+msg;
    require(RemoteId::decodeServiceData(packed).size()==2,"packed frames and duplicate identity suppression");
    require(RemoteId::decodeServiceData(packed.first(packed.size()-1)).isEmpty(),"truncated pack rejected as a whole");
    auto badsize=packed;badsize[3]=24;
    require(RemoteId::decodeServiceData(badsize).isEmpty(),"nonstandard packed message length rejected");
    const QUuid uuid("00112233-4455-6677-8899-aabbccddeeff");
    auto uuidId=RemoteId::decodeServiceData(prefix+basicId(3,uuid.toRfc4122()));
    require(uuidId.size()==1&&uuidId[0].value==uuid.toString(QUuid::WithoutBraces),"binary UUID retained");
    require(RemoteId::decodeServiceData(prefix+basicId(4,QByteArray::fromHex("000102"))).isEmpty(),"reserved session scheme");
    auto session=RemoteId::decodeServiceData(prefix+basicId(4,QByteArray::fromHex("e1010203")));
    require(session.size()==1&&session[0].value.startsWith("E1010203"),"binary session ID retained");
    QTemporaryDir dir;const auto path=dir.filePath("drones.sqlite3");
    {
        DroneLog log(path);require(log.isOpen(),"database opens");
        require(log.record(ids[0],"00:11:22:33:44:55",-60,100000),"first observation saved");
        require(log.record(ids[0],"00:11:22:33:44:55",-58,101000),"repeat observation saved");
        require(log.record(ids[0],"00:11:22:33:44:55",-55,162001),"return encounter saved");
        require(log.total()==1&&log.observations()==3,"deduplicate identity while counting receptions");
        require(log.rows().size()==1,"empty initial lookup lists all saved IDs");
        log.select(1,ids[0].value);
        require(log.encounters().size()==2,"new encounter after reception gap");
        auto sameValue=ids[0];sameValue.type=2;
        log.record(sameValue,"00:11:22:33:44:55",-60,163000);
        require(log.total()==2,"ID type is part of persistent identity key");
        log.setQuery("serial");require(log.rows().size()==2,"case-insensitive lookup");
        log.setQuery("%' OR 1=1 --");require(log.rows().isEmpty(),"literal bound lookup, no SQL injection");
        log.setQuery("%");require(log.rows().isEmpty(),"percent is not a wildcard");
        log.setQuery("");require(log.rows().size()==2,"clearing lookup restores all identifiers");
    }
    {
        DroneLog log(path);require(log.total()==2&&log.observations()==4,"records survive application restart");
        log.select(1,ids[0].value);require(log.encounters().size()==2,"encounter history persists");
    }
    DroneLog bad("/proc/qindasdr-test/forbidden.sqlite3");require(!bad.isOpen()&&!bad.error().isEmpty(),"storage failure does not silently lose logs");
    require(DroneLog::csvCell("=cmd")=="\"'=cmd\"","spreadsheet formula injection guard");
    require(DroneLog::csvCell("A\"B")=="\"A\"\"B\"","CSV quote escaping");
    std::printf("Drone protocol and log verification: %s\n",failures?"FAILED":"passed");return failures?1:0;
}
