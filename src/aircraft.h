// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include <QHash>
#include <QJsonObject>
#include <QPointF>
#include <QVariantList>
struct Aircraft {
    QString hex, flight;
    double lat=0, lon=0, track=0, seen=0, rssi=-99;
    bool position=false, hasTrack=false;
    QVariant altitude, speed, verticalRate;
    qint64 messages=0;
    QVector<QPointF> trail;
    QVariantMap toMap() const;
    QString altitudeLabel() const;
};
class AircraftStore {
public:
    void ingest(const QJsonObject &document);
    QVariantList rows() const;
    const QHash<QString,Aircraft> &aircraft() const { return m_aircraft; }
    int located() const;
    qint64 messages=0;
private:
    QHash<QString,Aircraft> m_aircraft;
};
