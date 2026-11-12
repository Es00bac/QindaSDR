// SPDX-License-Identifier: LGPL-3.0-or-later
#include "dsp.h"
#include "aircraft.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <cmath>
#include <numbers>
#include <cstdio>
#include <algorithm>
int main(int argc,char**argv) {
    QCoreApplication app(argc,argv);
    int failures=0;
    auto require=[&](bool ok,const char*message){if(!ok){std::fprintf(stderr,"FAIL: %s\n",message);++failures;}};
    // Known complex tones verify frequency direction, FFT shift and normalization.
    for(int tone:{-311,213}) {
        QByteArray iq(Sdr::fftSize*2*4,0);
        for(int i=0;i<iq.size()/2;++i){
            double phase=2*std::numbers::pi*tone*i/Sdr::fftSize;
            iq[2*i]=char(std::lround(127.5+64*std::cos(phase)));
            iq[2*i+1]=char(std::lround(127.5+64*std::sin(phase)));
        }
        auto bins=Sdr::spectrum(iq);
        auto peak=std::max_element(bins.begin(),bins.end());
        require(peak-bins.begin()==tone+Sdr::fftSize/2,"signed complex tone frequency");
        require(std::abs(*peak-20*std::log10(64/127.5))<0.1,"coherent Hann dBFS normalization");
    }
    require(Sdr::spectrum(QByteArray(100,0)).isEmpty(),"partial FFT input rejected");
    auto silent=Sdr::spectrum(QByteArray(Sdr::fftSize*2,char(128)));
    require(std::all_of(silent.begin(),silent.end(),[](double v){return std::isfinite(v)&&v<=-119;}),"DC removal / finite silence");
    AircraftStore store;
    auto parse=[](const char*json){return QJsonDocument::fromJson(json).object();};
    store.ingest(parse(R"({"messages":100,"aircraft":[
      {"hex":"a12345","flight":"TEST123 ","seen":1,"lat":40,"lon":-105,"seen_pos":1,"alt_baro":30000,"gs":400},
      {"hex":"abc123","seen":2,"alt_baro":10000},
      {"hex":"dead00","seen":70,"lat":20,"lon":40,"seen_pos":1},
      {"hex":"bad001","seen":1,"lat":190,"lon":0,"seen_pos":1},
      {"hex":"old001","seen":1,"lat":40,"lon":-105,"seen_pos":80}]})"));
    require(store.rows().size()==4,"expire stale aircraft");
    require(store.located()==1,"only valid fresh coordinates plot");
    require(store.messages==100,"decoder message count");
    require(store.aircraft().value("a12345").altitudeLabel()=="30000 ft baro","altitude is explicitly barometric, not AGL");
    require(store.rows().first().toMap().value("flight")=="TEST123","sort located first / trim callsign");
    require(!store.aircraft().value("abc123").speed.isValid(),"missing speed stays unknown");
    store.ingest(parse(R"({"messages":102,"aircraft":[{"hex":"a12345","seen":1,"lat":40.1,"lon":-105,"seen_pos":1}]})"));
    require(store.aircraft().value("a12345").trail.size()==2,"positions form trails");
    store.ingest(parse(R"({"messages":103,"aircraft":[{"hex":"a12345","seen":1}]})"));
    require(store.located()==0&&store.aircraft().value("a12345").trail.isEmpty(),"invalid position clears trail");
    store.ingest(parse(R"({"messages":104,"aircraft":[]})"));
    require(store.rows().isEmpty(),"removed targets leave display");
    Aircraft ground;ground.altitude="ground";require(ground.altitudeLabel()=="On ground","surface state is not a numeric altitude");
    std::printf("Core verification: %s\n",failures?"FAILED":"passed");return failures?1:0;
}
