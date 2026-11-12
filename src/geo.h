// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include <QPointF>
namespace Geo {
bool valid(double latitude,double longitude);
QPointF mercator(QPointF lonLat);
QPointF unproject(QPointF world);
double distanceNm(QPointF a,QPointF b);
double bearing(QPointF a,QPointF b);
QPointF destination(QPointF start,double nauticalMiles,double bearingDegrees);
}
