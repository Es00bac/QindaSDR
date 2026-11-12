// SPDX-License-Identifier: LGPL-3.0-or-later
#include "aircraft.h"
#include <QJsonArray>
#include <algorithm>
#include <cmath>
QString Aircraft::altitudeLabel() const {
    if(!altitude.isValid()||altitude.isNull())return "Altitude unknown";
    if(altitude.toString()=="ground")return "On ground";
    return altitude.toString()+" ft baro";
}
QVariantMap Aircraft::toMap() const {
    return {{"hex",hex},{"flight",flight.isEmpty()?hex.toUpper():flight},
        {"lat",lat},{"lon",lon},{"position",position},{"track",track},{"hasTrack",hasTrack},
        {"altitude",altitude},{"altitudeLabel",altitudeLabel()},{"speed",speed},{"verticalRate",verticalRate},
        {"seen",seen},{"rssi",rssi},{"messages",messages}};
}
void AircraftStore::ingest(const QJsonObject &document) {
    QHash<QString,Aircraft> next;
    messages=qint64(document.value("messages").toDouble());
    for (auto val: document.value("aircraft").toArray()) {
        auto o=val.toObject();
        const QString hex=o.value("hex").toString();
        if (hex.isEmpty() || o.value("seen").toDouble(999)>60) continue;
        Aircraft a=m_aircraft.value(hex);
        a.hex=hex; a.flight=o.value("flight").toString().trimmed();
        a.seen=o.value("seen").toDouble();
        a.messages=qint64(o.value("messages").toDouble());
        a.altitude=o.value("alt_baro").toVariant();
        a.speed=o.value("gs").toVariant();
        a.verticalRate=o.value("baro_rate").toVariant();
        a.rssi=o.value("rssi").toDouble(-99);
        a.hasTrack=o.value("track").isDouble(); a.track=o.value("track").toDouble();
        a.lat=o.value("lat").toDouble(); a.lon=o.value("lon").toDouble();
        a.position=o.value("lat").isDouble() && o.value("lon").isDouble()
            && std::isfinite(a.lat) && std::isfinite(a.lon)
            && std::abs(a.lat)<=90 && std::abs(a.lon)<=180
            && o.value("seen_pos").toDouble(999)<60;
        if (a.position && (a.trail.isEmpty() || a.trail.last()!=QPointF(a.lon,a.lat))) {
            a.trail.append({a.lon,a.lat});
            if (a.trail.size()>180) a.trail.removeFirst();
        }
        if (!a.position) a.trail.clear();
        next.insert(hex,a);
        if (next.size()>=256) break;
    }
    m_aircraft=std::move(next);
}
QVariantList AircraftStore::rows() const {
    auto values=m_aircraft.values();
    std::sort(values.begin(),values.end(),[](const Aircraft&a,const Aircraft&b){
        if (a.position!=b.position) return a.position>b.position;
        return a.hex<b.hex;
    });
    QVariantList result;
    for (const auto &a:values) result.append(a.toMap());
    return result;
}
int AircraftStore::located() const {
    return std::count_if(m_aircraft.begin(),m_aircraft.end(),[](const Aircraft&a){return a.position;});
}
