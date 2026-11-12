// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include <QByteArray>
#include <QString>
#include <QVector>
namespace RemoteId {
inline const QString serviceUuid="0000fffa-0000-1000-8000-00805f9b34fb";
struct Identity {
    int type=0, aircraftType=0, version=0;
    QString value;
    QByteArray raw;
};
struct SerialReport { Identity identity; QString address,source; int rssi=-127; };
QVector<SerialReport> decodeSerialLine(const QByteArray&line);
// Input is BlueZ's 0xFFFA service value (AD application code + counter + payload).
QVector<Identity> decodeServiceData(const QByteArray &data);
QString typeName(int type);
QString aircraftTypeName(int type);
}
