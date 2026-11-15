// SPDX-License-Identifier: LGPL-3.0-or-later
#include "geo.h"
#include "map_settings.h"
#include "burst_detector.h"
#include "packet_capture.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QThread>
#include <QFile>
#include <QDir>
#include <QLineF>
#include <QJsonDocument>
#include <cmath>
#include <limits>
#include <cstdio>
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);app.setOrganizationName("QindaSDRTests");app.setApplicationName("MapCapture");
    QTemporaryDir dir;qputenv("XDG_CONFIG_HOME",dir.path().toUtf8());
    int failures=0;auto require=[&](bool ok,const char*text){if(!ok){++failures;std::fprintf(stderr,"FAIL: %s\n",text);}};
    const auto roundtrip=Geo::unproject(Geo::mercator({-105,40}));
    require(QLineF(roundtrip,{-105,40}).length()<1e-9,"Mercator roundtrip");
    require(std::abs(Geo::distanceNm({0,0},{0,1})-60.04054)<0.001,"nautical mile geodesic distance");
    require(std::abs(Geo::distanceNm({179,0},{-179,0})-120.08108)<0.001,"dateline distance takes short route");
    require(std::abs(Geo::bearing({0,0},{1,0})-90)<1e-9,"eastward true bearing");
    require(std::abs(Geo::distanceNm({-105,40},Geo::destination({-105,40},25,220))-25)<1e-7,"range ring uses geographic distance");
    MapSettings settings(true);require(!settings.configured()&&std::isnan(settings.distanceTo(0,0)),"unset receiver is not invented");
    require(!settings.setLocation(91,0,"invalid"),"reject invalid latitude");
    require(!settings.setLocation(0,std::numeric_limits<double>::quiet_NaN(),"invalid"),"reject nonfinite longitude");
    require(settings.setLocation(40,-105,"Test receiver")&&settings.distanceTo(40,-105)<1e-9,"receiver location saved and used");
    settings.setOnline(true);require(!settings.online(),"test UI cannot fetch tiles");
    auto samples=[](int blocks,int amplitude){QByteArray data(blocks*4096,0);for(int i=0;i<data.size();++i)data[i]=char(128+amplitude);return data;};
    const auto noise=samples(260,0),pulse=samples(50,45),quiet=samples(100,0);
    BurstDetector detector;require(detector.feed(noise).isEmpty(),"noise warmup creates no captures");
    auto burst=detector.feed(pulse+quiet);
    require(burst.size()==1&&burst[0].aboveNoiseDb>6&&!burst[0].truncated,"unclassified energy burst retained");
    require(burst.size()==1&&burst[0].iq.size()>pulse.size(),"pretrigger and posttrigger samples retained");
    detector.reset();detector.feed(noise);
    require(detector.feed(samples(1,45)+quiet).isEmpty(),"single-block noise spike suppressed");
    detector.reset();detector.feed(noise);
    auto longBurst=detector.feed(samples(2050,45));
    require(longBurst.size()==1&&longBurst[0].truncated&&longBurst[0].iq.size()<=8192000,"continuous carrier bounded to two seconds");
    detector.reset();detector.feed(noise);detector.feed(pulse);
    require(!detector.finish().iq.isEmpty(),"stop preserves an unfinished burst");
    const auto bin=dir.filePath("bin");QDir().mkpath(bin);qputenv("PATH",bin.toUtf8());
    auto script=[&](const QString&name,const QByteArray&data){QFile f(bin+"/"+name);require(f.open(QIODevice::WriteOnly),"create decoder fixture");f.write(data);f.close();f.setPermissions(QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner);};
    script("qindasdr-rtl","#!/bin/sh\nwhile :; do /bin/sleep 1; done\n");
    script("rtl_433","#!/bin/sh\nprintf '%s\\n' '{\"model\":\"TEST-ONLY\",\"id\":1}'\n/bin/cat >/dev/null\n");
    auto spin=[](int ms){QElapsedTimer t;t.start();while(t.elapsed()<ms){QCoreApplication::processEvents();QThread::msleep(3);}};
    Receiver receiver;
    {
        PacketCapture capture(&receiver,dir.filePath("captures"));capture.start(433.92);spin(150);
        require(capture.active()&&receiver.frequency()==433.92,"capture tunes selected band");
        capture.ingest(noise);capture.ingest(pulse+quiet);spin(150);capture.stop();receiver.stop();
        require(capture.captureCount()==1&&capture.decodedCount()==1,"save unknown raw burst and separate decoded JSON");
        auto file=capture.captures().value(0).toMap().value("path").toString();QFile metadata(file+".json");require(metadata.open(QIODevice::ReadOnly),"open capture metadata");
        auto obj=QJsonDocument::fromJson(metadata.readAll()).object();
        require(obj.value("center_frequency_hz").toDouble()==433920000&&!obj.value("verified_packet").toBool(),"raw metadata uses captured band and preserves uncertainty");
        capture.start(915);spin(150);capture.ingest(noise);capture.ingest(pulse+quiet);spin(150);capture.stop();receiver.stop();
        require(capture.captureCount()==2,"second band never overwrites previous capture");
        require(capture.captures().value(0).toMap().value("frequency").toDouble()==915,"file index preserves per-capture frequency");
    }
    {
        PacketCapture restored(&receiver,dir.filePath("captures"));require(restored.captureCount()==2,"raw capture history survives restart");
        QFile quota(dir.filePath("captures/quota.bin"));require(quota.open(QIODevice::WriteOnly),"create sparse budget fixture");quota.resize(512LL*1024*1024);quota.close();
        restored.start();require(!restored.active()&&restored.status().contains("budget"),"storage budget stops capture without deleting history");
    }
    std::printf("Map and capture verification: %s\n",failures?"FAILED":"passed");return failures?1:0;
}
